#include "../../include/service/Auditoria.h"

#include <algorithm>
#include <cstdlib>
#include <sstream>
#include <vector>

#ifdef SGE_CON_POSTGRES
#include <libpq-fe.h>
#endif

using json = nlohmann::json;

namespace {

std::string variableEntorno(const char *nombre) {
    const char *valor = std::getenv(nombre);
    return valor == nullptr ? std::string() : std::string(valor);
}

std::string escaparCsv(const std::string &valor) {
    std::string copia = valor;
    std::replace(copia.begin(), copia.end(), '\n', ' ');
    std::replace(copia.begin(), copia.end(), '\r', ' ');
    const bool comillas = copia.find(',') != std::string::npos ||
                          copia.find('"') != std::string::npos;
    if (!comillas) {
        return copia;
    }
    std::string salida = "\"";
    for (char c : copia) {
        if (c == '"') {
            salida.push_back('"');
        }
        salida.push_back(c);
    }
    salida.push_back('"');
    return salida;
}

} // namespace

Auditoria::Auditoria() {
#ifdef SGE_CON_POSTGRES
    const std::string url = variableEntorno("DATABASE_URL");
    if (!url.empty()) {
        configurar(url);
    }
#else
    error_ = "Compilado sin libpq: auditoría PostgreSQL desactivada.";
#endif
}

Auditoria::~Auditoria() {
    std::lock_guard<std::mutex> bloqueo(mutex);
    desconectarSinBloqueo();
}

bool Auditoria::configurar(const std::string &url) {
    std::lock_guard<std::mutex> bloqueo(mutex);
#ifdef SGE_CON_POSTGRES
    url_ = url;
    if (url.empty()) {
        activa_ = false;
        desconectarSinBloqueo();
        return false;
    }
    activa_ = true;
    return conectarSinBloqueo();
#else
    (void)url;
    error_ = "Compilado sin libpq: auditoría PostgreSQL desactivada.";
    activa_ = false;
    return false;
#endif
}

bool Auditoria::activa() const {
    std::lock_guard<std::mutex> bloqueo(mutex);
    return activa_;
}

bool Auditoria::conectada() const {
    std::lock_guard<std::mutex> bloqueo(mutex);
#ifdef SGE_CON_POSTGRES
    return conectada_ && conexion_ != nullptr &&
           PQstatus(static_cast<PGconn *>(conexion_)) == CONNECTION_OK;
#else
    return false;
#endif
}

std::string Auditoria::estado() const {
    std::lock_guard<std::mutex> bloqueo(mutex);
    if (!activa_) {
        return "desactivada";
    }
#ifdef SGE_CON_POSTGRES
    if (!conectada_ || conexion_ == nullptr) {
        return "sin conexión";
    }
    if (PQstatus(static_cast<PGconn *>(conexion_)) != CONNECTION_OK) {
        return "conexión perdida";
    }
    return "conectada";
#else
    return "sin soporte libpq";
#endif
}

std::string Auditoria::ultimoError() const {
    std::lock_guard<std::mutex> bloqueo(mutex);
    return error_;
}

#ifdef SGE_CON_POSTGRES

bool Auditoria::conectarSinBloqueo() {
    if (url_.empty()) {
        return false;
    }
    if (conexion_ != nullptr) {
        return true;
    }
    PGconn *nueva = PQconnectdb(url_.c_str());
    if (nueva == nullptr || PQstatus(nueva) != CONNECTION_OK) {
        error_ = nueva != nullptr ? PQerrorMessage(nueva) : "No se pudo crear la conexión.";
        if (nueva != nullptr) {
            PQfinish(nueva);
        }
        conectada_ = false;
        conexion_ = nullptr;
        return false;
    }
    PQsetClientEncoding(nueva, "UTF8");
    conexion_ = nueva;
    conectada_ = true;
    error_.clear();
    return true;
}

void Auditoria::desconectarSinBloqueo() {
    if (conexion_ != nullptr) {
        PQfinish(static_cast<PGconn *>(conexion_));
        conexion_ = nullptr;
    }
    conectada_ = false;
}

bool Auditoria::ejecutar(const std::string &sql) {
    if (!conectarSinBloqueo()) {
        return false;
    }
    PGresult *resultado = PQexec(static_cast<PGconn *>(conexion_), sql.c_str());
    const ExecStatusType estado = resultado != nullptr ? PQresultStatus(resultado)
                                                       : PGRES_FATAL_ERROR;
    const bool ok = estado == PGRES_COMMAND_OK || estado == PGRES_TUPLES_OK;
    if (!ok) {
        error_ = resultado != nullptr ? PQresultErrorMessage(resultado)
                                      : PQerrorMessage(static_cast<PGconn *>(conexion_));
        if (resultado == nullptr || PQstatus(static_cast<PGconn *>(conexion_)) != CONNECTION_OK) {
            desconectarSinBloqueo();
        }
    }
    if (resultado != nullptr) {
        PQclear(resultado);
    }
    return ok;
}

std::string Auditoria::consultarEscalar(const std::string &sql) {
    if (!conectarSinBloqueo()) {
        return "";
    }
    PGresult *resultado = PQexec(static_cast<PGconn *>(conexion_), sql.c_str());
    std::string valor;
    if (resultado != nullptr && PQresultStatus(resultado) == PGRES_TUPLES_OK &&
        PQntuples(resultado) > 0) {
        valor = PQgetvalue(resultado, 0, 0);
    }
    if (resultado != nullptr) {
        PQclear(resultado);
    }
    return valor;
}

void Auditoria::registrar(const std::string &actor, const std::string &tipo,
                          const std::string &entidad, const std::string &entidadId,
                          const json &datos, int severidad) {
    std::lock_guard<std::mutex> bloqueo(mutex);
    if (!conectarSinBloqueo()) {
        return;
    }
    const std::string actorFinal = actor.empty() ? "core" : actor;
    const std::string datosTexto = datos.is_null() ? "{}" : datos.dump();
    const std::string severidadTexto =
        severidad > 0 ? std::to_string(severidad) : std::string();
    const char *parametros[6] = {
        actorFinal.c_str(), tipo.c_str(), entidad.c_str(), entidadId.c_str(),
        datosTexto.c_str(),
        severidadTexto.empty() ? nullptr : severidadTexto.c_str()};
    // El actor se fija en la sesión para que los triggers de la base lo lean.
    const char *parametroActor[1] = {actorFinal.c_str()};
    PGresult *configuracion = PQexecParams(
        static_cast<PGconn *>(conexion_),
        "SELECT set_config('sge.actor', $1, false);", 1, nullptr, parametroActor,
        nullptr, nullptr, 0);
    if (configuracion != nullptr) PQclear(configuracion);

    const char *sql =
        "INSERT INTO auditoria.eventos (actor, tipo, entidad, entidad_id, datos, severidad) "
        "VALUES ($1, $2, $3, NULLIF($4,''), $5::jsonb, $6::smallint);";
    PGresult *resultado = PQexecParams(static_cast<PGconn *>(conexion_), sql, 6, nullptr,
                                       parametros, nullptr, nullptr, 0);
    if (resultado == nullptr ||
        (PQresultStatus(resultado) != PGRES_TUPLES_OK &&
         PQresultStatus(resultado) != PGRES_COMMAND_OK)) {
        error_ = resultado != nullptr ? PQresultErrorMessage(resultado) : "Error de auditoría.";
        if (resultado != nullptr) PQclear(resultado);
        desconectarSinBloqueo();
        return;
    }
    PQclear(resultado);
}

bool Auditoria::guardarEmergencia(const json &item) {
    std::lock_guard<std::mutex> bloqueo(mutex);
    if (!conectarSinBloqueo()) {
        return false;
    }
    auto textoSeguro = [&item](const char *clave, const std::string &defecto = "") {
        if (!item.contains(clave) || item[clave].is_null() || !item[clave].is_string()) {
            return defecto;
        }
        return item[clave].get<std::string>();
    };
    const std::string id = textoSeguro("id");
    if (id.empty()) {
        return false;
    }
    const std::string datos = item.dump();
    const std::string reporte = textoSeguro("reporte_id", id);
    const std::string texto = textoSeguro("texto");
    const std::string transcripcion = textoSeguro("transcripcion");
    const std::string estado = textoSeguro("estado", "pendiente");
    const std::string origen = textoSeguro("origen", "panel");
    const std::string proveedor = textoSeguro("proveedor");
    const std::string modelo = textoSeguro("modelo");
    const std::string zona = textoSeguro("zona");
    const std::string telefono = textoSeguro("telefono");
    const std::string fecha = textoSeguro("fecha");
    const std::string unidad = textoSeguro("unidad");
    const std::string ruta =
        item.contains("ruta") && !item["ruta"].is_null() ? item["ruta"].dump() : "";
    const std::string severidad = std::to_string(item.value("severidad", 0));
    const std::string confianza =
        item.contains("confianza") && !item["confianza"].is_null()
            ? std::to_string(item["confianza"].get<double>())
            : "";
    const std::string lat = item.contains("lat") && !item["lat"].is_null()
                                ? std::to_string(item["lat"].get<double>())
                                : "";
    const std::string lng = item.contains("lng") && !item["lng"].is_null()
                                ? std::to_string(item["lng"].get<double>())
                                : "";
    const std::string x = item.contains("x") && !item["x"].is_null()
                              ? std::to_string(item["x"].get<int>())
                              : "";
    const std::string y = item.contains("y") && !item["y"].is_null()
                              ? std::to_string(item["y"].get<int>())
                              : "";
    const std::string eta = item.contains("eta_min") && !item["eta_min"].is_null()
                                ? std::to_string(item["eta_min"].get<double>())
                                : "";
    const std::string simulado = item.value("simulada", false) ? "true" : "false";
    const char *parametros[22] = {
        id.c_str(),
        reporte.c_str(),
        texto.c_str(),
        transcripcion.empty() ? nullptr : transcripcion.c_str(),
        severidad.c_str(),
        confianza.empty() ? nullptr : confianza.c_str(),
        estado.c_str(),
        origen.c_str(),
        proveedor.c_str(),
        modelo.c_str(),
        zona.empty() ? nullptr : zona.c_str(),
        lat.empty() ? nullptr : lat.c_str(),
        lng.empty() ? nullptr : lng.c_str(),
        x.empty() ? nullptr : x.c_str(),
        y.empty() ? nullptr : y.c_str(),
        telefono.empty() ? nullptr : telefono.c_str(),
        fecha.empty() ? nullptr : fecha.c_str(),
        simulado.c_str(),
        unidad.empty() ? nullptr : unidad.c_str(),
        ruta.empty() ? nullptr : ruta.c_str(),
        eta.empty() ? nullptr : eta.c_str(),
        datos.c_str()};
    const char *sql =
        "INSERT INTO sge.emergencias "
        "(id,reporte_id,texto,transcripcion,severidad,confianza,estado,origen,proveedor,modelo,"
        " zona,lat,lng,x,y,telefono,fecha,simulada,unidad_id,ruta,eta_min,datos,actualizada_en) "
        "VALUES ($1,$2,$3,$4,$5::smallint,$6::double precision,$7,$8,$9,$10,$11,"
        "$12::double precision,$13::double precision,$14::integer,$15::integer,$16,"
        "NULLIF($17,'')::timestamptz,$18::boolean,$19,$20::jsonb,$21::double precision,"
        "$22::jsonb,now()) "
        "ON CONFLICT (id) DO UPDATE SET "
        "texto=EXCLUDED.texto, transcripcion=EXCLUDED.transcripcion, "
        "severidad=EXCLUDED.severidad, confianza=EXCLUDED.confianza, estado=EXCLUDED.estado, "
        "origen=EXCLUDED.origen, proveedor=EXCLUDED.proveedor, modelo=EXCLUDED.modelo, "
        "zona=EXCLUDED.zona, lat=EXCLUDED.lat, lng=EXCLUDED.lng, x=EXCLUDED.x, y=EXCLUDED.y, "
        "telefono=EXCLUDED.telefono, fecha=EXCLUDED.fecha, simulada=EXCLUDED.simulada, "
        "unidad_id=EXCLUDED.unidad_id, ruta=EXCLUDED.ruta, eta_min=EXCLUDED.eta_min, "
        "datos=EXCLUDED.datos, actualizada_en=now();";
    PGresult *resultado = PQexecParams(static_cast<PGconn *>(conexion_), sql, 22, nullptr,
                                       parametros, nullptr, nullptr, 0);
    bool ok = resultado != nullptr &&
              (PQresultStatus(resultado) == PGRES_TUPLES_OK ||
               PQresultStatus(resultado) == PGRES_COMMAND_OK);
    if (!ok) {
        error_ = resultado != nullptr ? PQresultErrorMessage(resultado) : "Error al guardar emergencia.";
    }
    if (resultado != nullptr) PQclear(resultado);
    if (!ok) return false;

    // Departamentos y estado de atención.
    if (item.contains("departamentos") && item["departamentos"].is_array()) {
        std::string limpiar = "DELETE FROM sge.emergencia_departamentos WHERE emergencia_id='" +
                              id + "';";
        ejecutar(limpiar);
        for (const json &depto : item["departamentos"]) {
            if (!depto.is_string()) continue;
            const std::string nombre = depto.get<std::string>();
            bool atendida = false;
            if (item.contains("atenciones") && item["atenciones"].is_object()) {
                atendida = item["atenciones"].value(nombre, false);
            }
            const char *parametrosDepto[3] = {id.c_str(), nombre.c_str(),
                                              atendida ? "true" : "false"};
            const char *sqlDepto =
                "INSERT INTO sge.emergencia_departamentos "
                "(emergencia_id,departamento,atendida,atendida_en) "
                "VALUES ($1,$2,$3::boolean, CASE WHEN $3::boolean THEN now() ELSE NULL END) "
                "ON CONFLICT (emergencia_id,departamento) DO UPDATE SET "
                "atendida=EXCLUDED.atendida, atendida_en=EXCLUDED.atendida_en;";
            PGresult *r = PQexecParams(static_cast<PGconn *>(conexion_), sqlDepto, 3, nullptr,
                                       parametrosDepto, nullptr, nullptr, 0);
            if (r != nullptr) PQclear(r);
        }
    }
    return true;
}

bool Auditoria::guardarUnidad(const json &item) {
    std::lock_guard<std::mutex> bloqueo(mutex);
    if (!conectarSinBloqueo()) {
        return false;
    }
    const std::string id = item.value("id", "");
    if (id.empty()) return false;
    const std::string departamento = item.value("departamento", "");
    const std::string estado = item.value("estado", "disponible");
    const std::string zona = item.contains("zona") && item["zona"].is_string()
                                ? item["zona"].get<std::string>()
                                : "";
    const std::string x = item.contains("x") && !item["x"].is_null()
                              ? std::to_string(item["x"].get<int>())
                              : "";
    const std::string y = item.contains("y") && !item["y"].is_null()
                              ? std::to_string(item["y"].get<int>())
                              : "";
    const std::string lat = item.contains("lat") && !item["lat"].is_null()
                                ? std::to_string(item["lat"].get<double>())
                                : "";
    const std::string lng = item.contains("lng") && !item["lng"].is_null()
                                ? std::to_string(item["lng"].get<double>())
                                : "";
    const std::string efectividad = std::to_string(item.value("efectividad", 1.0));
    const std::string velocidad = std::to_string(item.value("velocidad", 30.0));
    const char *parametros[10] = {
        id.c_str(), departamento.c_str(), x.empty() ? nullptr : x.c_str(),
        y.empty() ? nullptr : y.c_str(), lat.empty() ? nullptr : lat.c_str(),
        lng.empty() ? nullptr : lng.c_str(), efectividad.c_str(), velocidad.c_str(),
        zona.empty() ? nullptr : zona.c_str(), estado.c_str()};
    const char *sql =
        "INSERT INTO sge.unidades (id,departamento,x,y,lat,lng,efectividad,velocidad,zona,estado,actualizado_en) "
        "VALUES ($1,$2,$3::integer,$4::integer,$5::double precision,$6::double precision,"
        "$7::double precision,$8::double precision,$9,$10,now()) "
        "ON CONFLICT (id) DO UPDATE SET departamento=EXCLUDED.departamento, x=EXCLUDED.x, "
        "y=EXCLUDED.y, lat=EXCLUDED.lat, lng=EXCLUDED.lng, efectividad=EXCLUDED.efectividad, "
        "velocidad=EXCLUDED.velocidad, zona=EXCLUDED.zona, estado=EXCLUDED.estado, "
        "actualizado_en=now();";
    PGresult *resultado = PQexecParams(static_cast<PGconn *>(conexion_), sql, 10, nullptr,
                                       parametros, nullptr, nullptr, 0);
    const bool ok = resultado != nullptr &&
              (PQresultStatus(resultado) == PGRES_TUPLES_OK ||
               PQresultStatus(resultado) == PGRES_COMMAND_OK);
    if (!ok) {
        error_ = resultado != nullptr ? PQresultErrorMessage(resultado) : "Error al guardar unidad.";
    }
    if (resultado != nullptr) PQclear(resultado);
    return ok;
}

bool Auditoria::guardarEncuesta(const json &item) {
    std::lock_guard<std::mutex> bloqueo(mutex);
    if (!conectarSinBloqueo()) {
        return false;
    }
    const std::string id = item.value("id", "");
    if (id.empty()) return false;
    const std::string emergencia = item.value("emergencia_id", "");
    const std::string telefono = item.value("telefonoUsuario", "");
    const std::string departamento = item.value("departamento", "");
    const std::string calificacion = std::to_string(item.value("calificacion", 5));
    const std::string comentario = item.value("comentario", "");
    const char *parametros[6] = {
        id.c_str(), emergencia.empty() ? nullptr : emergencia.c_str(), telefono.c_str(),
        departamento.c_str(), calificacion.c_str(), comentario.c_str()};
    const char *sql =
        "INSERT INTO sge.encuestas "
        "(id,emergencia_id,telefono,departamento,calificacion,comentario) "
        "VALUES ($1,$2,$3,$4,$5::smallint,$6) "
        "ON CONFLICT (id) DO UPDATE SET emergencia_id=EXCLUDED.emergencia_id, "
        "telefono=EXCLUDED.telefono, departamento=EXCLUDED.departamento, "
        "calificacion=EXCLUDED.calificacion, comentario=EXCLUDED.comentario;";
    PGresult *resultado = PQexecParams(static_cast<PGconn *>(conexion_), sql, 6, nullptr,
                                       parametros, nullptr, nullptr, 0);
    const bool ok = resultado != nullptr &&
              (PQresultStatus(resultado) == PGRES_TUPLES_OK ||
               PQresultStatus(resultado) == PGRES_COMMAND_OK);
    if (resultado != nullptr) PQclear(resultado);
    return ok;
}

bool Auditoria::eliminarEncuesta(const std::string &id) {
    std::lock_guard<std::mutex> bloqueo(mutex);
    if (!conectarSinBloqueo()) {
        return false;
    }
    const char *parametros[1] = {id.c_str()};
    PGresult *resultado = PQexecParams(
        static_cast<PGconn *>(conexion_),
        "DELETE FROM sge.encuestas WHERE id=$1;",
        1, nullptr, parametros, nullptr, nullptr, 0);
    const bool ok = resultado != nullptr &&
              (PQresultStatus(resultado) == PGRES_TUPLES_OK ||
               PQresultStatus(resultado) == PGRES_COMMAND_OK);
    if (resultado != nullptr) PQclear(resultado);
    return ok;
}

bool Auditoria::limpiarEstado() {
    std::lock_guard<std::mutex> bloqueo(mutex);
    // Las encuestas viven en el ABB del servidor y se conservan al reiniciar las
    // operaciones; por eso no se incluyen en el TRUNCATE.
    return ejecutar(
        "TRUNCATE sge.emergencia_departamentos, sge.emergencias, sge.unidades "
        "RESTART IDENTITY CASCADE;");
}

json Auditoria::cargarEmergencias() {
    std::lock_guard<std::mutex> bloqueo(mutex);
    json lista = json::array();
    if (!conectarSinBloqueo()) {
        return lista;
    }
    PGresult *resultado = PQexec(
        static_cast<PGconn *>(conexion_),
        "SELECT datos FROM sge.emergencias ORDER BY fecha ASC, id ASC;");
    if (resultado != nullptr && PQresultStatus(resultado) == PGRES_TUPLES_OK) {
        for (int i = 0; i < PQntuples(resultado); ++i) {
            try {
                lista.push_back(json::parse(PQgetvalue(resultado, i, 0)));
            } catch (const std::exception &) {
            }
        }
    }
    if (resultado != nullptr) PQclear(resultado);
    return lista;
}

json Auditoria::cargarUnidades() {
    std::lock_guard<std::mutex> bloqueo(mutex);
    json lista = json::array();
    if (!conectarSinBloqueo()) {
        return lista;
    }
    PGresult *resultado = PQexec(
        static_cast<PGconn *>(conexion_),
        "SELECT id,departamento,x,y,lat,lng,efectividad,velocidad,zona,estado "
        "FROM sge.unidades ORDER BY id;");
    if (resultado != nullptr && PQresultStatus(resultado) == PGRES_TUPLES_OK) {
        for (int i = 0; i < PQntuples(resultado); ++i) {
            json item;
            item["id"] = PQgetvalue(resultado, i, 0);
            item["departamento"] = PQgetvalue(resultado, i, 1);
            item["x"] = PQgetisnull(resultado, i, 2) ? 0 : std::stoi(PQgetvalue(resultado, i, 2));
            item["y"] = PQgetisnull(resultado, i, 3) ? 0 : std::stoi(PQgetvalue(resultado, i, 3));
            item["lat"] = PQgetisnull(resultado, i, 4) ? json(nullptr)
                                                       : json(std::stod(PQgetvalue(resultado, i, 4)));
            item["lng"] = PQgetisnull(resultado, i, 5) ? json(nullptr)
                                                       : json(std::stod(PQgetvalue(resultado, i, 5)));
            item["efectividad"] = PQgetisnull(resultado, i, 6)
                                      ? 1.0
                                      : std::stod(PQgetvalue(resultado, i, 6));
            item["velocidad"] = PQgetisnull(resultado, i, 7)
                                    ? 30.0
                                    : std::stod(PQgetvalue(resultado, i, 7));
            item["zona"] = PQgetisnull(resultado, i, 8) ? json(nullptr)
                                                        : json(PQgetvalue(resultado, i, 8));
            item["estado"] = PQgetvalue(resultado, i, 9);
            item["nombre"] = item["id"];
            item["disponible"] = item["estado"] == "disponible";
            lista.push_back(item);
        }
    }
    if (resultado != nullptr) PQclear(resultado);
    return lista;
}

json Auditoria::cargarEncuestas() {
    std::lock_guard<std::mutex> bloqueo(mutex);
    json lista = json::array();
    if (!conectarSinBloqueo()) {
        return lista;
    }
    PGresult *resultado = PQexec(
        static_cast<PGconn *>(conexion_),
        "SELECT id, telefono, departamento, calificacion, comentario, "
        "COALESCE(emergencia_id,'') FROM sge.encuestas ORDER BY calificacion, id;");
    if (resultado != nullptr && PQresultStatus(resultado) == PGRES_TUPLES_OK) {
        for (int i = 0; i < PQntuples(resultado); ++i) {
            lista.push_back({
                {"id", PQgetvalue(resultado, i, 0)},
                {"telefonoUsuario", PQgetvalue(resultado, i, 1)},
                {"departamento", PQgetvalue(resultado, i, 2)},
                {"calificacion", std::stoi(PQgetvalue(resultado, i, 3))},
                {"comentario", PQgetvalue(resultado, i, 4)},
                {"emergencia_id", PQgetvalue(resultado, i, 5)},
            });
        }
    }
    if (resultado != nullptr) PQclear(resultado);
    return lista;
}

namespace {

const char *FILTROS_SQL =
    " WHERE ($1 = '' OR tipo ILIKE '%' || $1 || '%') "
    " AND ($2 = '' OR entidad = $2) "
    " AND ($3 = '' OR entidad_id = $3) "
    " AND ($4 = '' OR datos::text ILIKE '%' || $4 || '%' "
    "      OR tipo ILIKE '%' || $4 || '%' OR entidad_id ILIKE '%' || $4 || '%') ";

json filaEvento(PGresult *resultado, int fila) {
    json item;
    item["id"] = std::stoll(PQgetvalue(resultado, fila, 0));
    item["ocurrido_en"] = PQgetvalue(resultado, fila, 1);
    item["actor"] = PQgetvalue(resultado, fila, 2);
    item["tipo"] = PQgetvalue(resultado, fila, 3);
    item["entidad"] = PQgetvalue(resultado, fila, 4);
    item["entidad_id"] = PQgetisnull(resultado, fila, 5) ? json(nullptr)
                                                          : json(PQgetvalue(resultado, fila, 5));
    try {
        item["datos"] = json::parse(PQgetvalue(resultado, fila, 6));
    } catch (const std::exception &) {
        item["datos"] = PQgetvalue(resultado, fila, 6);
    }
    if (PQgetisnull(resultado, fila, 7)) {
        item["cambios"] = nullptr;
    } else {
        try {
            item["cambios"] = json::parse(PQgetvalue(resultado, fila, 7));
        } catch (const std::exception &) {
            item["cambios"] = PQgetvalue(resultado, fila, 7);
        }
    }
    return item;
}

} // namespace

json Auditoria::consultarEventos(const std::string &tipo, const std::string &entidad,
                                 const std::string &entidadId, const std::string &texto,
                                 int limite, int desplazamiento) {
    std::lock_guard<std::mutex> bloqueo(mutex);
    json salida = {{"eventos", json::array()}, {"total", 0}, {"limite", limite},
                   {"desplazamiento", desplazamiento}};
    if (!conectarSinBloqueo()) {
        return salida;
    }
    const std::string limiteTexto = std::to_string(std::max(1, std::min(500, limite)));
    const std::string offsetTexto = std::to_string(std::max(0, desplazamiento));
    const char *parametros[6] = {tipo.c_str(), entidad.c_str(), entidadId.c_str(),
                                 texto.c_str(), limiteTexto.c_str(), offsetTexto.c_str()};

    const std::string sqlConteo =
        std::string("SELECT count(*) FROM auditoria.eventos") + FILTROS_SQL + ";";
    PGresult *conteo = PQexecParams(static_cast<PGconn *>(conexion_), sqlConteo.c_str(), 4,
                                    nullptr, parametros, nullptr, nullptr, 0);
    if (conteo != nullptr && PQresultStatus(conteo) == PGRES_TUPLES_OK &&
        PQntuples(conteo) > 0) {
        salida["total"] = std::stoll(PQgetvalue(conteo, 0, 0));
    }
    if (conteo != nullptr) PQclear(conteo);

    const std::string sql =
        std::string("SELECT id, to_char(ocurrido_en, 'YYYY-MM-DD HH24:MI:SS'), actor, tipo, "
                    "entidad, entidad_id, datos::text, cambios::text "
                    "FROM auditoria.eventos") +
        FILTROS_SQL + " ORDER BY id DESC LIMIT $5::integer OFFSET $6::integer;";
    PGresult *resultado = PQexecParams(static_cast<PGconn *>(conexion_), sql.c_str(), 6,
                                       nullptr, parametros, nullptr, nullptr, 0);
    if (resultado != nullptr && PQresultStatus(resultado) == PGRES_TUPLES_OK) {
        for (int i = 0; i < PQntuples(resultado); ++i) {
            salida["eventos"].push_back(filaEvento(resultado, i));
        }
    } else if (resultado != nullptr) {
        error_ = PQresultErrorMessage(resultado);
    }
    if (resultado != nullptr) PQclear(resultado);
    return salida;
}

json Auditoria::resumenEventos() {
    std::lock_guard<std::mutex> bloqueo(mutex);
    json salida = {{"total", 0}, {"por_tipo", json::array()}, {"ultimo", nullptr}};
    if (!conectarSinBloqueo()) {
        return salida;
    }
    PGresult *total = PQexec(static_cast<PGconn *>(conexion_),
                             "SELECT count(*), max(ocurrido_en) FROM auditoria.eventos;");
    if (total != nullptr && PQresultStatus(total) == PGRES_TUPLES_OK && PQntuples(total) > 0) {
        salida["total"] = std::stoll(PQgetvalue(total, 0, 0));
        if (!PQgetisnull(total, 0, 1)) {
            salida["ultimo"] = PQgetvalue(total, 0, 1);
        }
    }
    if (total != nullptr) PQclear(total);

    PGresult *tipos = PQexec(
        static_cast<PGconn *>(conexion_),
        "SELECT tipo, count(*) FROM auditoria.eventos GROUP BY tipo "
        "ORDER BY count(*) DESC, tipo LIMIT 25;");
    if (tipos != nullptr && PQresultStatus(tipos) == PGRES_TUPLES_OK) {
        for (int i = 0; i < PQntuples(tipos); ++i) {
            salida["por_tipo"].push_back(
                {{"tipo", PQgetvalue(tipos, i, 0)}, {"total", std::stoll(PQgetvalue(tipos, i, 1))}});
        }
    }
    if (tipos != nullptr) PQclear(tipos);
    return salida;
}

std::string Auditoria::exportarCsv(const std::string &tipo, const std::string &entidad,
                                   const std::string &entidadId, const std::string &texto) {
    std::lock_guard<std::mutex> bloqueo(mutex);
    if (!conectarSinBloqueo()) {
        return "id,ocurrido_en,actor,tipo,entidad,entidad_id,datos\n";
    }
    const char *parametros[4] = {tipo.c_str(), entidad.c_str(), entidadId.c_str(),
                                 texto.c_str()};
    const std::string sql =
        std::string("SELECT id, to_char(ocurrido_en, 'YYYY-MM-DD HH24:MI:SS'), actor, tipo, "
                    "entidad, COALESCE(entidad_id,''), datos::text "
                    "FROM auditoria.eventos") +
        FILTROS_SQL + " ORDER BY id DESC LIMIT 5000;";
    PGresult *resultado = PQexecParams(static_cast<PGconn *>(conexion_), sql.c_str(), 4,
                                       nullptr, parametros, nullptr, nullptr, 0);
    std::ostringstream salida;
    salida << "id,ocurrido_en,actor,tipo,entidad,entidad_id,datos\n";
    if (resultado != nullptr && PQresultStatus(resultado) == PGRES_TUPLES_OK) {
        for (int i = 0; i < PQntuples(resultado); ++i) {
            for (int columna = 0; columna < 7; ++columna) {
                if (columna > 0) salida << ',';
                salida << escaparCsv(PQgetvalue(resultado, i, columna));
            }
            salida << '\n';
        }
    }
    if (resultado != nullptr) PQclear(resultado);
    return salida.str();
}

#else // SGE_CON_POSTGRES

bool Auditoria::conectarSinBloqueo() { return false; }
void Auditoria::desconectarSinBloqueo() {}
bool Auditoria::ejecutar(const std::string &) { return false; }
std::string Auditoria::consultarEscalar(const std::string &) { return ""; }

void Auditoria::registrar(const std::string &, const std::string &, const std::string &,
                          const std::string &, const json &, int) {}
bool Auditoria::guardarEmergencia(const json &) { return false; }
bool Auditoria::guardarUnidad(const json &) { return false; }
bool Auditoria::guardarEncuesta(const json &) { return false; }
bool Auditoria::eliminarEncuesta(const std::string &) { return false; }
bool Auditoria::limpiarEstado() { return false; }
json Auditoria::cargarEmergencias() { return json::array(); }
json Auditoria::cargarUnidades() { return json::array(); }
json Auditoria::cargarEncuestas() { return json::array(); }
json Auditoria::consultarEventos(const std::string &, const std::string &, const std::string &,
                                 const std::string &, int limite, int desplazamiento) {
    return {{"eventos", json::array()}, {"total", 0}, {"limite", limite},
            {"desplazamiento", desplazamiento}};
}
json Auditoria::resumenEventos() { return {{"total", 0}, {"por_tipo", json::array()}}; }
std::string Auditoria::exportarCsv(const std::string &, const std::string &, const std::string &,
                                   const std::string &) {
    return "id,ocurrido_en,actor,tipo,entidad,entidad_id,datos\n";
}

#endif // SGE_CON_POSTGRES
