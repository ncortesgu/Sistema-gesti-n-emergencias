#include "../../include/service/ServicioOperaciones.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <iostream>

using json = nlohmann::json;

namespace {

const std::vector<std::string> DEPARTAMENTOS = {
    "bomberos",
    "policia",
    "ambulancia",
    "defensa_civil",
};

bool esNumero(const json &valor) {
    return valor.is_number_integer() || valor.is_number_unsigned() ||
           valor.is_number_float();
}

// ---- Lectura del mapa (config/mapa.json) ----

double numeroObligatorio(const json &objeto, const char *clave,
                         const std::string &contexto) {
    if (!objeto.is_object() || !objeto.contains(clave) || !esNumero(objeto[clave])) {
        throw std::invalid_argument(contexto + ": falta el número '" + clave + "'.");
    }
    return objeto[clave].get<double>();
}

PuntoRuta leerPunto(const json &valor, const std::string &contexto) {
    if (!valor.is_array() || valor.size() != 2 || !esNumero(valor[0]) ||
        !esNumero(valor[1])) {
        throw std::invalid_argument(contexto + ": cada punto debe ser [lat, lng].");
    }
    return PuntoRuta{valor[0].get<double>(), valor[1].get<double>()};
}

// Pasa una fracción (0 a 1) de la zona a la cuadrícula entera 0-1000 del motor.
int aCuadricula(double fraccion) {
    const long redondeado = std::lround(fraccion * 1000.0);
    return static_cast<int>(std::max(0L, std::min(1000L, redondeado)));
}

// Construye el grafo a partir del JSON del mapa y devuelve la descripción
// normalizada que se expone en GET /api/mapa. Lanza std::invalid_argument si hay
// datos inválidos.
//
// Formato: {"nodos": [{"lat", "lng", "nombre"?}],
//           "aristas": [{"a", "b", "km"?, "geometria"?: [[lat, lng], ...],
//                        "doble_sentido"? (true), "vel_max_kmh"? (0 = sin límite)}],
//           "bbox"?: {"norte", "sur", "oeste", "este"},
//           "instalaciones"?: [{"nombre", "tipo", "lat", "lng", ...}]}
// `a` y `b` son posiciones en la lista de nodos. La cuadrícula 0-1000 se calcula
// así: x = (lng - oeste) / (este - oeste) * 1000, y = (norte - lat) / (norte - sur) * 1000.
json construirMapa(const json &datos, GrafoVial &grafo) {
    if (!datos.is_object() || !datos.contains("nodos") || !datos["nodos"].is_array() ||
        datos["nodos"].empty()) {
        throw std::invalid_argument("El mapa necesita una lista 'nodos' con al menos un nodo.");
    }

    // 1) Nodos: se leen todos primero para poder calcular la zona.
    const json &listaNodos = datos["nodos"];
    std::vector<std::string> nombres;
    std::vector<double> latitudes;
    std::vector<double> longitudes;
    double minLat = 90.0, maxLat = -90.0, minLng = 180.0, maxLng = -180.0;
    for (std::size_t i = 0; i < listaNodos.size(); ++i) {
        const std::string contexto = "nodo " + std::to_string(i);
        const json &item = listaNodos[i];
        const double lat = numeroObligatorio(item, "lat", contexto);
        const double lng = numeroObligatorio(item, "lng", contexto);
        if (lat < -90.0 || lat > 90.0 || lng < -180.0 || lng > 180.0) {
            throw std::invalid_argument(contexto + ": coordenadas fuera de rango.");
        }
        latitudes.push_back(lat);
        longitudes.push_back(lng);
        nombres.push_back(item.contains("nombre") && item["nombre"].is_string()
                              ? item["nombre"].get<std::string>()
                              : "N" + std::to_string(i));
        minLat = std::min(minLat, lat);
        maxLat = std::max(maxLat, lat);
        minLng = std::min(minLng, lng);
        maxLng = std::max(maxLng, lng);
    }

    // 2) Zona: la del archivo si es válida; si no, la que abarcan los nodos más un margen.
    double norte = 0.0, sur = 0.0, oeste = 0.0, este = 0.0;
    bool zonaValida = false;
    if (datos.contains("bbox") && datos["bbox"].is_object()) {
        const json &b = datos["bbox"];
        if (b.contains("norte") && b.contains("sur") && b.contains("oeste") &&
            b.contains("este") && esNumero(b["norte"]) && esNumero(b["sur"]) &&
            esNumero(b["oeste"]) && esNumero(b["este"])) {
            norte = b["norte"].get<double>();
            sur = b["sur"].get<double>();
            oeste = b["oeste"].get<double>();
            este = b["este"].get<double>();
            zonaValida = norte > sur && este > oeste;
        }
    }
    if (!zonaValida) {
        const double margenLat = std::max((maxLat - minLat) * 0.05, 0.0005);
        const double margenLng = std::max((maxLng - minLng) * 0.05, 0.0005);
        sur = minLat - margenLat;
        norte = maxLat + margenLat;
        oeste = minLng - margenLng;
        este = maxLng + margenLng;
    }

    // 3) Grafo: nodos con su posición en la cuadrícula 0-1000 y escala en km.
    for (std::size_t i = 0; i < nombres.size(); ++i) {
        const int x = aCuadricula((longitudes[i] - oeste) / (este - oeste));
        const int y = aCuadricula((norte - latitudes[i]) / (norte - sur));
        grafo.agregarNodo(nombres[i], latitudes[i], longitudes[i], x, y);
    }
    grafo.definirZona(norte, sur, oeste, este); // para medir distancias con Haversine
    const double latMedia = (norte + sur) / 2.0;
    const double lngMedia = (este + oeste) / 2.0;
    grafo.definirEscalaCuadricula(
        GrafoVial::distanciaHaversineKm(latMedia, oeste, latMedia, este) / 1000.0,
        GrafoVial::distanciaHaversineKm(sur, lngMedia, norte, lngMedia) / 1000.0);

    // 4) Calles.
    if (datos.contains("aristas")) {
        if (!datos["aristas"].is_array()) {
            throw std::invalid_argument("'aristas' debe ser una lista.");
        }
        const json &listaAristas = datos["aristas"];
        for (std::size_t i = 0; i < listaAristas.size(); ++i) {
            const std::string contexto = "arista " + std::to_string(i);
            const json &item = listaAristas[i];
            if (!item.is_object() || !item.contains("a") || !item.contains("b") ||
                !item["a"].is_number_integer() || !item["b"].is_number_integer()) {
                throw std::invalid_argument(
                    contexto + ": 'a' y 'b' deben ser enteros (posición del nodo en la lista).");
            }
            double km = -1.0;
            if (item.contains("km")) {
                if (!esNumero(item["km"])) {
                    throw std::invalid_argument(contexto + ": 'km' debe ser un número.");
                }
                km = item["km"].get<double>();
            }
            std::vector<PuntoRuta> geometria;
            if (item.contains("geometria")) {
                if (!item["geometria"].is_array()) {
                    throw std::invalid_argument(contexto + ": 'geometria' debe ser una lista.");
                }
                for (const json &punto : item["geometria"]) {
                    geometria.push_back(leerPunto(punto, contexto));
                }
            }
            OpcionesCalle opciones;
            opciones.km = km;
            opciones.geometria = geometria;
            if (item.contains("doble_sentido")) {
                if (!item["doble_sentido"].is_boolean()) {
                    throw std::invalid_argument(contexto + ": 'doble_sentido' debe ser true o false.");
                }
                opciones.dobleSentido = item["doble_sentido"].get<bool>();
            }
            if (item.contains("vel_max_kmh")) {
                if (!esNumero(item["vel_max_kmh"])) {
                    throw std::invalid_argument(contexto + ": 'vel_max_kmh' debe ser un número.");
                }
                opciones.velMaxKmH = item["vel_max_kmh"].get<double>();
            }
            try {
                grafo.agregarArista(item["a"].get<int>(), item["b"].get<int>(), opciones);
            } catch (const std::out_of_range &) {
                throw std::invalid_argument(contexto + ": nodo inexistente.");
            } catch (const std::invalid_argument &error) {
                throw std::invalid_argument(contexto + ": " + error.what());
            }
        }
    }

    // 5) Instalaciones (hospitales, estaciones, bases): solo se validan y se exponen.
    json instalaciones = json::array();
    if (datos.contains("instalaciones")) {
        if (!datos["instalaciones"].is_array()) {
            throw std::invalid_argument("'instalaciones' debe ser una lista.");
        }
        const json &lista = datos["instalaciones"];
        for (std::size_t i = 0; i < lista.size(); ++i) {
            const std::string contexto = "instalación " + std::to_string(i);
            const json &item = lista[i];
            if (!item.is_object() || !item.contains("nombre") || !item["nombre"].is_string() ||
                !item.contains("tipo") || !item["tipo"].is_string()) {
                throw std::invalid_argument(contexto + ": necesita 'nombre' y 'tipo' de texto.");
            }
            instalaciones.push_back({
                {"id", item.value("id", std::string("INST-") + std::to_string(i))},
                {"nombre", item["nombre"]},
                {"tipo", item["tipo"]},
                {"lat", numeroObligatorio(item, "lat", contexto)},
                {"lng", numeroObligatorio(item, "lng", contexto)},
                {"ficticia", item.value("ficticia", false)},
                {"verificada", item.value("verificada", false)},
            });
        }
    }

    // 6) Descripción normalizada (lo que ve la API es lo que usa el algoritmo).
    json nodosJson = json::array();
    json aristasJson = json::array();
    for (int id = 0; id < grafo.cantidadNodos(); ++id) {
        const NodoVial &nodo = grafo.obtenerNodo(id);
        nodosJson.push_back({{"id", nodo.id}, {"nombre", nodo.nombre}, {"lat", nodo.lat},
                             {"lng", nodo.lng}, {"x", nodo.x}, {"y", nodo.y}});
    }
    for (const CalleVial &calle : grafo.todasLasCalles()) { // una entrada por calle
        json geometria = json::array();
        for (const PuntoRuta &punto : calle.geometria) {
            geometria.push_back({punto.lat, punto.lng});
        }
        aristasJson.push_back({{"a", calle.a}, {"b", calle.b}, {"km", calle.km},
                               {"geometria", geometria}, {"doble_sentido", calle.dobleSentido},
                               {"vel_max_kmh", calle.velMaxKmH}});
    }

    return {
        {"cargado", true},
        {"nombre", datos.value("nombre", std::string("Mapa"))},
        {"simulacion", datos.value("simulacion", false)},
        {"bbox", {{"norte", norte}, {"sur", sur}, {"oeste", oeste}, {"este", este}}},
        {"nodos", nodosJson},
        {"aristas", aristasJson},
        {"instalaciones", instalaciones},
    };
}

} // namespace

ServicioOperaciones::ServicioOperaciones() : contador(1000) {}

std::string ServicioOperaciones::normalizarDepartamento(const std::string &valor) {
    std::string normalizado;
    for (char caracter : valor) {
        const unsigned char byte = static_cast<unsigned char>(caracter);
        if (std::isalnum(byte)) {
            normalizado.push_back(static_cast<char>(std::tolower(byte)));
        } else if (caracter == ' ' || caracter == '-') {
            normalizado.push_back('_');
        }
    }
    if (normalizado == "bombero" || normalizado == "bomberos") return "bomberos";
    if (normalizado == "policia" || normalizado == "policial") return "policia";
    if (normalizado == "ambulancia" || normalizado == "ambulancias" ||
        normalizado == "medico" || normalizado == "medica") {
        return "ambulancia";
    }
    if (normalizado == "defensa_civil" || normalizado == "defensacivil" ||
        normalizado == "proteccion_civil" || normalizado == "proteccioncivil") {
        return "defensa_civil";
    }
    return "";
}

bool ServicioOperaciones::departamentoValido(const std::string &departamento) {
    return std::find(DEPARTAMENTOS.begin(), DEPARTAMENTOS.end(), departamento) !=
           DEPARTAMENTOS.end();
}

int ServicioOperaciones::leerEntero(const json &datos, const char *clave,
                                    const json &alternativa, int defecto) {
    if (datos.contains(clave) && esNumero(datos[clave])) {
        return datos[clave].get<int>();
    }
    if (alternativa.is_object() && alternativa.contains(clave) &&
        esNumero(alternativa[clave])) {
        return alternativa[clave].get<int>();
    }
    return defecto;
}

double ServicioOperaciones::leerDouble(const json &datos, const char *clave,
                                       const json &alternativa, double defecto) {
    if (datos.contains(clave) && esNumero(datos[clave])) {
        return datos[clave].get<double>();
    }
    if (alternativa.is_object() && alternativa.contains(clave) &&
        esNumero(alternativa[clave])) {
        return alternativa[clave].get<double>();
    }
    return defecto;
}

std::string ServicioOperaciones::leerTexto(const json &datos, const char *clave,
                                           const json &alternativa) {
    if (datos.contains(clave) && datos[clave].is_string()) {
        return datos[clave].get<std::string>();
    }
    if (alternativa.is_object() && alternativa.contains(clave) &&
        alternativa[clave].is_string()) {
        return alternativa[clave].get<std::string>();
    }
    return "";
}

json ServicioOperaciones::aJson(const Registro &registro) const {
    const Emergencia &emergencia = registro.emergencia;
    json item;
    item["id"] = emergencia.getId();
    item["reporte_id"] =
        registro.reporteId.empty() ? emergencia.getId() : registro.reporteId;
    item["texto"] = emergencia.getTexto();
    item["transcripcion"] = emergencia.getTranscripcion().empty()
                                ? json(nullptr)
                                : json(emergencia.getTranscripcion());
    item["informe"] = registro.informe;
    item["justificacion"] = registro.justificacion;
    item["severidad"] = emergencia.getSeveridad();
    item["departamentos"] = emergencia.getDepartamentos();
    if (emergencia.getConfianza() < 0.0) {
        item["confianza"] = nullptr;
    } else {
        item["confianza"] = emergencia.getConfianza();
    }
    item["fecha"] = emergencia.getFechaHora();
    item["origen"] = registro.origen;
    if (registro.tieneUbicacion) {
        item["x"] = emergencia.getUbicacion().getX();
        item["y"] = emergencia.getUbicacion().getY();
    } else {
        item["x"] = nullptr;
        item["y"] = nullptr;
    }

    json atenciones = json::object();
    bool todasAtendidas = true;
    for (const std::string &departamento : emergencia.getDepartamentos()) {
        const auto it = registro.atenciones.find(departamento);
        const bool atendida = it != registro.atenciones.end() && it->second;
        atenciones[departamento] = atendida;
        if (!atendida) {
            todasAtendidas = false;
        }
    }
    item["atenciones"] = atenciones;
    item["unidad"] = registro.unidad.empty() ? json(nullptr) : json(registro.unidad);
    if (registro.ruta.valida()) {
        json puntos = json::array();
        for (const PuntoRuta &punto : registro.ruta.puntos) {
            puntos.push_back({punto.lat, punto.lng});
        }
        item["ruta"] = {
            {"distancia_km", registro.ruta.distanciaKm},
            {"puntos", puntos},
            {"nodos", registro.ruta.nodos},
        };
        item["eta_min"] = registro.etaMin;
    } else {
        item["ruta"] = nullptr;
        item["eta_min"] = nullptr;
    }
    item["estado"] = todasAtendidas ? "atendida" : "pendiente";
    item["proveedor"] = emergencia.getProveedor();
    item["modelo"] = emergencia.getModelo();
    return item;
}

void ServicioOperaciones::cargarUnidadesSinBloqueo(const std::string &ruta) {
    if (ruta.empty()) {
        return;
    }
    unidadesFile = ruta;
    std::ifstream archivo(ruta);
    if (!archivo) {
        std::cerr << "No se encontró el archivo de unidades: " << ruta << "\n";
        return;
    }

    json datos;
    try {
        archivo >> datos;
    } catch (const std::exception &excepcion) {
        std::cerr << "JSON de unidades inválido: " << excepcion.what() << "\n";
        return;
    }

    if (!datos.contains("unidades") || !datos["unidades"].is_array()) {
        return;
    }

    for (const json &item : datos["unidades"]) {
        if (!item.is_object()) continue;
        const std::string departamento =
            normalizarDepartamento(item.value("departamento", ""));
        const std::string id = item.value("id", "");
        if (!departamentoValido(departamento) || id.empty()) continue;

        const int x = item.value("x", 0);
        const int y = item.value("y", 0);
        if (x < 0 || x > 1000 || y < 0 || y > 1000) continue;

        try {
            recursos.registrarUnidad(
                departamento,
                id,
                item.value("efectividad", 1.0),
                item.value("velocidad", 30.0),
                coordenadas(x, y));
        } catch (const std::exception &excepcion) {
            std::cerr << "No se pudo registrar la unidad " << id << ": "
                      << excepcion.what() << "\n";
        }
    }
}

void ServicioOperaciones::cargarUnidades(const std::string &ruta) {
    std::lock_guard<std::mutex> bloqueo(mutex);
    cargarUnidadesSinBloqueo(ruta);
}

bool ServicioOperaciones::cargarMapa(const std::string &ruta) {
    std::lock_guard<std::mutex> bloqueo(mutex);
    if (ruta.empty()) {
        return false;
    }
    std::ifstream archivo(ruta);
    if (!archivo) {
        std::cerr << "No se encontró el archivo de mapa: " << ruta << "\n";
        return false;
    }

    json datos;
    try {
        archivo >> datos;
    } catch (const std::exception &excepcion) {
        std::cerr << "JSON de mapa inválido: " << excepcion.what() << "\n";
        return false;
    }

    try {
        GrafoVial nuevo;
        json descripcion = construirMapa(datos, nuevo);
        mapa = std::move(nuevo);
        mapaJson = std::move(descripcion);
        mapaCargado = true;
        recursos.setMapa(&mapa);
        std::cout << "Mapa cargado: " << mapa.cantidadNodos() << " nodos, "
                  << mapa.cantidadAristas() << " calles (" << ruta << ").\n";
        return true;
    } catch (const std::exception &excepcion) {
        std::cerr << "Mapa inválido (" << ruta << "): " << excepcion.what() << "\n";
        return false;
    }
}

json ServicioOperaciones::obtenerMapa() const {
    std::lock_guard<std::mutex> bloqueo(mutex);
    if (!mapaCargado) {
        return {{"cargado", false}};
    }
    return mapaJson;
}

void ServicioOperaciones::guardarUnidadesSinBloqueo() const {
    if (unidadesFile.empty()) {
        return;
    }
    json documento;
    documento["unidades"] = json::array();
    for (const UnidadVista &unidad : recursos.listarUnidades()) {
        documento["unidades"].push_back({
            {"id", unidad.id},
            {"departamento", unidad.departamento},
            {"x", unidad.x},
            {"y", unidad.y},
            {"efectividad", unidad.efectividad},
            {"velocidad", unidad.velocidad},
        });
    }
    std::ofstream archivo(unidadesFile);
    if (!archivo) {
        std::cerr << "No se pudo guardar el archivo de unidades: " << unidadesFile
                  << "\n";
        return;
    }
    archivo << documento.dump(2) << "\n";
}

json ServicioOperaciones::crearEmergencia(const json &datos) {
    std::lock_guard<std::mutex> bloqueo(mutex);

    const json clasificacion =
        datos.contains("clasificacion") && datos["clasificacion"].is_object()
            ? datos["clasificacion"]
            : json::object();

    const int severidad = leerEntero(datos, "severidad", clasificacion, 0);
    if (severidad < 1 || severidad > 5) {
        throw ErrorOperacion(422, "La severidad debe estar entre 1 y 5.");
    }

    std::vector<std::string> departamentos;
    auto agregarDepartamento = [&departamentos](const json &valor) {
        if (!valor.is_string()) return;
        const std::string normalizado =
            ServicioOperaciones::normalizarDepartamento(valor.get<std::string>());
        if (ServicioOperaciones::departamentoValido(normalizado) &&
            std::find(departamentos.begin(), departamentos.end(), normalizado) ==
                departamentos.end()) {
            departamentos.push_back(normalizado);
        }
    };

    if (datos.contains("departamentos") && datos["departamentos"].is_array()) {
        for (const json &valor : datos["departamentos"]) agregarDepartamento(valor);
    }
    if (clasificacion.contains("departamentos") &&
        clasificacion["departamentos"].is_array()) {
        for (const json &valor : clasificacion["departamentos"]) agregarDepartamento(valor);
    }
    if (clasificacion.contains("departamento")) {
        agregarDepartamento(clasificacion["departamento"]);
    }

    if (departamentos.empty()) {
        throw ErrorOperacion(422, "La emergencia no tiene departamentos válidos.");
    }

    std::string texto = datos.value("texto", "");
    const std::string transcripcion = datos.value("transcripcion", "");
    if (texto.empty()) texto = transcripcion;
    if (texto.empty()) {
        throw ErrorOperacion(422, "La emergencia no tiene texto ni transcripción.");
    }

    const std::string informe = leerTexto(datos, "informe", clasificacion);
    const std::string justificacion = leerTexto(datos, "justificacion", clasificacion);
    const std::string origen = datos.value("origen", "texto");

    bool tieneUbicacion = false;
    int x = 0;
    int y = 0;
    if (datos.contains("x") && datos.contains("y") && esNumero(datos["x"]) &&
        esNumero(datos["y"])) {
        x = datos["x"].get<int>();
        y = datos["y"].get<int>();
        tieneUbicacion = true;
    } else if (datos.contains("ubicacion") && datos["ubicacion"].is_object() &&
               datos["ubicacion"].contains("x") && datos["ubicacion"].contains("y")) {
        x = datos["ubicacion"]["x"].get<int>();
        y = datos["ubicacion"]["y"].get<int>();
        tieneUbicacion = true;
    }
    if (tieneUbicacion && (x < 0 || x > 1000 || y < 0 || y > 1000)) {
        throw ErrorOperacion(422, "Las coordenadas deben estar entre 0 y 1000.");
    }

    double confianza = leerDouble(datos, "confianza", clasificacion, -1.0);
    if (confianza >= 0.0) {
        confianza = std::max(0.0, std::min(1.0, confianza));
    }

    ++contador;
    const std::string id = "EMG-" + std::to_string(contador);
    const std::string reporteId = datos.value("reporte_id", id);
    const std::string fecha =
        datos.value("fecha", GeneradorDatos::fechaHoraActual());

    Emergencia emergencia;
    emergencia.setId(id);
    emergencia.setTexto(texto);
    emergencia.setTranscripcion(transcripcion);
    emergencia.setSeveridad(severidad);
    emergencia.setSeveridadEtiqueta(
        severidad == 1 ? "Crítica"
                       : severidad == 2 ? "Alta"
                                         : severidad == 3 ? "Media"
                                                          : severidad == 4 ? "Baja"
                                                                           : "Informativa");
    emergencia.setDepartamentoPrincipal(departamentos.front());
    emergencia.setDepartamentos(departamentos);
    emergencia.setConfianza(confianza);
    emergencia.setRequiereRevision(confianza >= 0.0 && confianza < 0.55);
    emergencia.setProveedor(datos.value("proveedor", "panel"));
    emergencia.setModelo(datos.value("modelo", ""));
    emergencia.setAdvertencia(informe);
    emergencia.setTelefonoReportante(generador.generarTelefono());
    emergencia.setFechaHora(fecha);
    if (tieneUbicacion) {
        emergencia.setUbicacion(coordenadas(x, y));
    }

    for (const std::string &departamento : departamentos) {
        Usuario usuario(emergencia.getUbicacion(),
                        emergencia.getTelefonoReportante(),
                        severidad,
                        departamento);
        usuario.setId(id);
        gestor.registrarUsuario(usuario);
    }

    Registro registro;
    registro.emergencia = emergencia;
    registro.reporteId = reporteId;
    registro.informe = informe;
    registro.justificacion = justificacion;
    registro.origen = origen;
    registro.tieneUbicacion = tieneUbicacion;
    registros[id] = registro;

    return aJson(registros[id]);
}

json ServicioOperaciones::listarEmergencias(const std::string &estado,
                                            const std::string &departamento) const {
    std::lock_guard<std::mutex> bloqueo(mutex);
    const std::string filtroDepartamento = normalizarDepartamento(departamento);
    std::vector<json> items;
    for (const auto &par : registros) {
        const json item = aJson(par.second);
        if (!filtroDepartamento.empty()) {
            bool pertenece = false;
            for (const json &depto : item["departamentos"]) {
                if (depto.get<std::string>() == filtroDepartamento) {
                    pertenece = true;
                    break;
                }
            }
            if (!pertenece) continue;
        }
        if (!estado.empty() && item["estado"].get<std::string>() != estado) {
            continue;
        }
        items.push_back(item);
    }

    std::sort(items.begin(), items.end(), [](const json &a, const json &b) {
        if (a["severidad"].get<int>() != b["severidad"].get<int>()) {
            return a["severidad"].get<int>() < b["severidad"].get<int>();
        }
        if (a["fecha"].get<std::string>() != b["fecha"].get<std::string>()) {
            return a["fecha"].get<std::string>() < b["fecha"].get<std::string>();
        }
        return a["id"].get<std::string>() < b["id"].get<std::string>();
    });

    json resultado = json::array();
    for (const json &item : items) resultado.push_back(item);
    return resultado;
}

json ServicioOperaciones::obtenerEmergencia(const std::string &id) const {
    std::lock_guard<std::mutex> bloqueo(mutex);
    const auto it = registros.find(id);
    if (it == registros.end()) {
        throw ErrorOperacion(404, "Emergencia no encontrada.");
    }
    return aJson(it->second);
}

json ServicioOperaciones::atender(const std::string &id,
                                  const std::string &departamento,
                                  bool atendida) {
    std::lock_guard<std::mutex> bloqueo(mutex);
    auto it = registros.find(id);
    if (it == registros.end()) {
        throw ErrorOperacion(404, "Emergencia no encontrada.");
    }

    Registro &registro = it->second;
    const std::string normalizado = normalizarDepartamento(departamento);
    if (!departamentoValido(normalizado)) {
        throw ErrorOperacion(422, "Departamento inválido.");
    }
    const std::vector<std::string> departamentos =
        registro.emergencia.getDepartamentos();
    if (std::find(departamentos.begin(), departamentos.end(), normalizado) ==
        departamentos.end()) {
        throw ErrorOperacion(422, "El departamento no está asignado a la emergencia.");
    }

    if (atendida) {
        if (registro.atenciones[normalizado]) {
            return aJson(registro);
        }
        // Sin mapa vial no se asigna unidad (ni por distancia euclidiana): es un error
        // de configuración y se informa antes de tocar la cola.
        if (!mapaCargado) {
            throw ErrorOperacion(
                503, "Error de configuración: no hay un mapa vial cargado; no se puede asignar unidad.");
        }
        Usuario usuario;
        if (!gestor.atenderPorId(normalizado, id, usuario)) {
            throw ErrorOperacion(409, "La emergencia ya no está en esa cola.");
        }
        if (registro.unidad.empty()) {
            std::string idUnidad;
            Ruta rutaUnidad;
            double etaMin = -1.0;
            ResultadoAsignacion resultado = ResultadoAsignacion::SinRutaVial;

            // Deshace la atención: la emergencia vuelve a su cola, pendiente.
            auto devolverACola = [&]() {
                Usuario pendiente(registro.emergencia.getUbicacion(),
                                  registro.emergencia.getTelefonoReportante(),
                                  registro.emergencia.getSeveridad(), normalizado);
                pendiente.setId(id);
                gestor.registrarUsuario(pendiente);
            };

            try {
                // Una emergencia sin ubicación no tiene nodo vial: no hay ruta posible.
                if (registro.tieneUbicacion) {
                    resultado = recursos.asignarUnidadVial(usuario, idUnidad, rutaUnidad, etaMin);
                }
            } catch (...) {
                devolverACola(); // un error inesperado no debe perder la emergencia
                throw;
            }
            if (resultado == ResultadoAsignacion::SinRutaVial) {
                // Ninguna unidad tiene ruta válida: la emergencia sigue pendiente.
                devolverACola();
                throw ErrorOperacion(
                    409, registro.tieneUbicacion
                             ? "Ninguna unidad libre tiene una ruta vial válida hasta la emergencia; sigue pendiente."
                             : "La emergencia no tiene ubicación: no se puede calcular una ruta vial; sigue pendiente.");
            }
            if (resultado == ResultadoAsignacion::Asignada) {
                registro.unidad = idUnidad;
                registro.ruta = rutaUnidad;
                registro.etaMin = etaMin;
            }
            // SinUnidadesLibres: comportamiento de siempre (atención registrada, sin unidad).
        }
        registro.atenciones[normalizado] = true;
    } else {
        registro.atenciones[normalizado] = false;
        if (!registro.unidad.empty()) {
            std::string idUnidad = registro.unidad;
            recursos.liberarUnidad(idUnidad);
            registro.unidad.clear();
            registro.ruta = Ruta();
            registro.etaMin = -1.0;
        }
        Usuario usuario(registro.emergencia.getUbicacion(),
                        registro.emergencia.getTelefonoReportante(),
                        registro.emergencia.getSeveridad(),
                        normalizado);
        usuario.setId(id);
        gestor.registrarUsuario(usuario);
    }

    return aJson(registro);
}

json ServicioOperaciones::registrarUnidad(const std::string &departamento,
                                          const std::string &id, int x, int y,
                                          double efectividad, double velocidad) {
    std::lock_guard<std::mutex> bloqueo(mutex);
    const std::string normalizado = normalizarDepartamento(departamento);
    if (!departamentoValido(normalizado)) {
        throw ErrorOperacion(422, "Departamento inv?lido.");
    }
    if (id.empty()) {
        throw ErrorOperacion(422, "La unidad debe tener un identificador.");
    }
    if (x < 0 || x > 1000 || y < 0 || y > 1000) {
        throw ErrorOperacion(422, "Las coordenadas deben estar entre 0 y 1000.");
    }
    if (!std::isfinite(velocidad) || velocidad <= 0.0) {
        throw ErrorOperacion(422, "La velocidad debe ser un número finito mayor que cero.");
    }
    try {
        recursos.registrarUnidad(normalizado, id, efectividad, velocidad,
                                 coordenadas(x, y));
    } catch (const std::invalid_argument &excepcion) {
        throw ErrorOperacion(409, excepcion.what());
    }
    guardarUnidadesSinBloqueo();
    for (const UnidadVista &unidad : recursos.listarUnidades()) {
        if (unidad.id == id) {
            return {
                {"id", unidad.id},
                {"nombre", unidad.id},
                {"departamento", unidad.departamento},
                {"estado", "disponible"},
                {"disponible", true},
                {"x", unidad.x},
                {"y", unidad.y},
                {"efectividad", unidad.efectividad},
                {"velocidad", unidad.velocidad},
            };
        }
    }
    throw ErrorOperacion(500, "La unidad se registr? pero no se pudo leer.");
}

json ServicioOperaciones::listarUnidades() const {
    std::lock_guard<std::mutex> bloqueo(mutex);
    json unidades = json::array();
    for (const UnidadVista &unidad : recursos.listarUnidades()) {
        json item;
        item["id"] = unidad.id;
        item["nombre"] = unidad.id;
        item["departamento"] = unidad.departamento;
        item["estado"] = unidad.asignada ? "en servicio" : "disponible";
        item["disponible"] = !unidad.asignada;
        item["x"] = unidad.x;
        item["y"] = unidad.y;
        item["efectividad"] = unidad.efectividad;
        item["velocidad"] = unidad.velocidad;
        unidades.push_back(item);
    }
    return unidades;
}

bool ServicioOperaciones::liberarUnidad(const std::string &id) {
    std::lock_guard<std::mutex> bloqueo(mutex);
    std::string idUnidad = id;
    if (!recursos.liberarUnidad(idUnidad)) {
        return false;
    }
    for (auto &par : registros) {
        if (par.second.unidad == id) {
            par.second.unidad.clear();
            par.second.ruta = Ruta();
            par.second.etaMin = -1.0;
        }
    }
    return true;
}

void ServicioOperaciones::reiniciar() {
    std::lock_guard<std::mutex> bloqueo(mutex);
    registros.clear();
    contador = 1000;
    gestor = GestorDepartamentos();
    recursos = GestorRecursos();
    if (mapaCargado) {
        recursos.setMapa(&mapa); // el gestor nuevo no conoce el mapa
    }
    cargarUnidadesSinBloqueo(unidadesFile);
}
