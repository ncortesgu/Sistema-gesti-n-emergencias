#include "../../include/service/ServicioOperaciones.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>

using json = nlohmann::json;

namespace {

const std::vector<std::string> DEPARTAMENTOS = {
    "bomberos",
    "policia",
    "ambulancia",
    "defensa_civil",
};

// En una ciudad densa un punto puede estar a más de 150 m de una vía arterial
// (el valor de laboratorio de RADIO_ENGANCHE_KM). Se usa un radio urbano mayor.
constexpr double RADIO_ENGANCHE_CIUDAD_KM = 0.800;

const char *PREFIJO_DEPARTAMENTO(const std::string &departamento) {
    if (departamento == "bomberos") return "BOM";
    if (departamento == "policia") return "POL";
    if (departamento == "ambulancia") return "AMB";
    return "DC";
}

bool esNumero(const json &valor) {
    return valor.is_number_integer() || valor.is_number_unsigned() ||
           valor.is_number_float();
}

json atencionAJson(const std::string &emergenciaId, const std::string &departamento,
                   const std::string &unidadId, const std::string &estado, double etaMin,
                   const Ruta &ruta, bool finalizada) {
    json puntos = json::array();
    for (const PuntoRuta &punto : ruta.puntos) {
        puntos.push_back({punto.lat, punto.lng});
    }
    return {
        {"emergencia_id", emergenciaId},
        {"departamento", departamento},
        {"unidad", unidadId},
        {"estado", estado},
        {"eta_min", etaMin >= 0.0 ? json(etaMin) : json(nullptr)},
        {"distancia_km", ruta.distanciaKm > 0.0 ? json(ruta.distanciaKm) : json(nullptr)},
        {"ruta", {{"puntos", puntos}}},
        {"finalizada", finalizada},
    };
}

std::string fechaHoraDesdeEpoch(long long segundos) {
    if (segundos <= 0) {
        return "";
    }
    const std::time_t tiempo = static_cast<std::time_t>(segundos);
    std::tm desglose{};
#ifdef _WIN32
    localtime_s(&desglose, &tiempo);
#else
    localtime_r(&tiempo, &desglose);
#endif
    std::ostringstream salida;
    salida << std::put_time(&desglose, "%Y-%m-%d %H:%M:%S");
    return salida.str();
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
// normalizada que se expone en GET /api/mapa.
//
// Formato: {"nodos": [{"lat", "lng", "nombre"?}],
//           "aristas": [{"a", "b", "km"?, "geometria"?: [[lat, lng], ...],
//                        "doble_sentido"? (true), "vel_max_kmh"? (0 = sin límite)}],
//           "bbox"?: {"norte", "sur", "oeste", "este"},
//           "instalaciones"?: [{"nombre", "tipo", "lat", "lng", ...}]}
json construirMapa(const json &datos, GrafoVial &grafo) {
    if (!datos.is_object() || !datos.contains("nodos") || !datos["nodos"].is_array() ||
        datos["nodos"].empty()) {
        throw std::invalid_argument("El mapa necesita una lista 'nodos' con al menos un nodo.");
    }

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

    for (std::size_t i = 0; i < nombres.size(); ++i) {
        const int x = aCuadricula((longitudes[i] - oeste) / (este - oeste));
        const int y = aCuadricula((norte - latitudes[i]) / (norte - sur));
        grafo.agregarNodo(nombres[i], latitudes[i], longitudes[i], x, y);
    }
    grafo.definirZona(norte, sur, oeste, este);
    const double latMedia = (norte + sur) / 2.0;
    const double lngMedia = (este + oeste) / 2.0;
    grafo.definirEscalaCuadricula(
        GrafoVial::distanciaHaversineKm(latMedia, oeste, latMedia, este) / 1000.0,
        GrafoVial::distanciaHaversineKm(sur, lngMedia, norte, lngMedia) / 1000.0);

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

    json nodosJson = json::array();
    json aristasJson = json::array();
    for (int id = 0; id < grafo.cantidadNodos(); ++id) {
        const NodoVial &nodo = grafo.obtenerNodo(id);
        nodosJson.push_back({{"id", nodo.id}, {"nombre", nodo.nombre}, {"lat", nodo.lat},
                             {"lng", nodo.lng}, {"x", nodo.x}, {"y", nodo.y}});
    }
    for (const CalleVial &calle : grafo.todasLasCalles()) {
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
        {"fuente", datos.value("fuente", json::object())},
        {"bbox", {{"norte", norte}, {"sur", sur}, {"oeste", oeste}, {"este", este}}},
        {"nodos", nodosJson},
        {"aristas", aristasJson},
        {"instalaciones", instalaciones},
    };
}

} // namespace

ServicioOperaciones::ServicioOperaciones()
    : contador(1000), rngFlota(std::random_device{}()) {}

ServicioOperaciones::~ServicioOperaciones() {
    detenerSimulacion();
    detenerAutomatizacion();
}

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
    item["severidad_etiqueta"] = emergencia.getSeveridadEtiqueta();
    item["departamentos"] = emergencia.getDepartamentos();
    if (emergencia.getConfianza() < 0.0) {
        item["confianza"] = nullptr;
    } else {
        item["confianza"] = emergencia.getConfianza();
    }
    item["fecha"] = emergencia.getFechaHora();
    item["origen"] = registro.origen;
    item["telefono"] = emergencia.getTelefonoReportante();
    item["simulada"] = registro.simulada;
    item["zona"] = registro.zonaId.empty() ? json(nullptr) : json(registro.zonaId);
    item["zona_nombre"] =
        registro.zonaNombre.empty() ? json(nullptr) : json(registro.zonaNombre);

    if (registro.tieneUbicacion) {
        const coordenadas ubicacion = emergencia.getUbicacion();
        item["x"] = ubicacion.getX();
        item["y"] = ubicacion.getY();
        if (zonas.tieneBbox()) {
            const auto [lat, lng] = zonas.aGeografico(ubicacion);
            item["lat"] = lat;
            item["lng"] = lng;
        } else {
            item["lat"] = nullptr;
            item["lng"] = nullptr;
        }
    } else {
        item["x"] = nullptr;
        item["y"] = nullptr;
        item["lat"] = nullptr;
        item["lng"] = nullptr;
    }

    json departamentoZona = nullptr;
    if (!registro.zonaId.empty()) {
        if (const ZonaCiudad *zona = zonas.porId(registro.zonaId)) {
            // getDepartamentos() devuelve por valor: hay que guardar el vector una
            // sola vez para que begin() y end() pertenezcan al mismo contenedor.
            const std::vector<std::string> departamentosEmergencia =
                emergencia.getDepartamentos();
            for (const std::string &depto : zona->departamentos) {
                if (std::find(departamentosEmergencia.begin(),
                              departamentosEmergencia.end(),
                              depto) != departamentosEmergencia.end()) {
                    departamentoZona = depto;
                    break;
                }
            }
        }
    }
    item["departamento_zona"] = departamentoZona;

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
    const json despachos = despachosDe(emergencia.getId());
    item["despachos"] = despachos;
    bool enCamino = false;
    bool atendiendo = false;
    for (const json &despacho : despachos) {
        const std::string estado = despacho.value("estado", "");
        enCamino = enCamino || estado == "en_camino";
        atendiendo = atendiendo || estado == "atendiendo";
    }
    item["estado_operativo"] =
        enCamino ? "en_camino" : atendiendo ? "atendiendo" : todasAtendidas ? "atendida" : "pendiente";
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

json ServicioOperaciones::despachosDe(const std::string &id) const {
    json lista = json::array();
    const double escala = std::max(0.01, autoMinutosPorSegundo.load());
    for (const AtencionVista &atencion : recursos.listarAtencionesActivas()) {
        if (atencion.idUsuario != id) {
            continue;
        }
        const double restanteMin =
            atencion.tiempoLlegadaRestante + atencion.tiempoAtencionRestante;
        lista.push_back({
            {"departamento", atencion.departamento},
            {"unidad", atencion.idUnidad},
            {"estado", atencion.estado == EstadoAtencion::EnCamino ? "en_camino" : "atendiendo"},
            {"eta_min", atencion.tiempoLlegadaRestante},
            {"restante_min", restanteMin},
            {"restante_seg", restanteMin / escala},
        });
    }
    return lista;
}

json ServicioOperaciones::unidadAJson(const UnidadVista &unidad) const {
    json item;
    item["id"] = unidad.id;
    item["nombre"] = unidad.id;
    item["departamento"] = unidad.departamento;
    item["estado"] = unidad.asignada ? "en servicio" : "disponible";
    item["disponible"] = !unidad.asignada;
    std::string actividad = "disponible";
    std::string emergenciaId;
    double restanteSegundos = -1.0;
    Ruta rutaUnidad;
    double etaUnidad = -1.0;
    const double escala = std::max(0.01, autoMinutosPorSegundo.load());
    for (const AtencionVista &atencion : recursos.listarAtencionesActivas()) {
        if (atencion.idUnidad != unidad.id) {
            continue;
        }
        actividad = atencion.estado == EstadoAtencion::EnCamino ? "en_camino" : "atendiendo";
        emergenciaId = atencion.idUsuario;
        restanteSegundos =
            (atencion.tiempoLlegadaRestante + atencion.tiempoAtencionRestante) / escala;
        rutaUnidad = atencion.ruta;
        etaUnidad = atencion.tiempoLlegadaInicial;
        break;
    }
    item["actividad"] = actividad;
    item["emergencia_id"] = emergenciaId.empty() ? json(nullptr) : json(emergenciaId);
    item["restante_seg"] = restanteSegundos;
    if (rutaUnidad.valida()) {
        json puntos = json::array();
        for (const PuntoRuta &punto : rutaUnidad.puntos) {
            puntos.push_back({punto.lat, punto.lng});
        }
        item["ruta"] = {
            {"distancia_km", rutaUnidad.distanciaKm},
            {"puntos", puntos},
        };
        item["eta_min"] = etaUnidad;
    } else {
        item["ruta"] = nullptr;
        item["eta_min"] = nullptr;
    }
    item["x"] = unidad.x;
    item["y"] = unidad.y;
    item["efectividad"] = unidad.efectividad;
    item["velocidad"] = unidad.velocidad;
    if (zonas.tieneBbox()) {
        const auto [lat, lng] = zonas.aGeografico(coordenadas(unidad.x, unidad.y));
        item["lat"] = lat;
        item["lng"] = lng;
        if (const ZonaCiudad *zona = zonas.porPunto(lat, lng)) {
            item["zona"] = zona->id;
            item["zona_nombre"] = zona->nombre;
        } else {
            item["zona"] = nullptr;
            item["zona_nombre"] = nullptr;
        }
    } else {
        item["lat"] = nullptr;
        item["lng"] = nullptr;
        item["zona"] = nullptr;
        item["zona_nombre"] = nullptr;
    }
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

        int x = item.value("x", 0);
        int y = item.value("y", 0);
        const bool tieneLatLng = item.contains("lat") && item.contains("lng") &&
                                 esNumero(item["lat"]) && esNumero(item["lng"]);
        if (tieneLatLng && zonas.tieneBbox()) {
            const coordenadas conversion =
                zonas.aCuadricula(item["lat"].get<double>(), item["lng"].get<double>());
            x = conversion.getX();
            y = conversion.getY();
        }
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

        ZonasCiudad nuevasZonas;
        nuevasZonas.cargar(datos);

        mapa = std::move(nuevo);
        zonas = std::move(nuevasZonas);
        mapaJson = std::move(descripcion);
        mapaJson["ciudad"] = zonas.ciudad();
        mapaJson["zonas"] = zonas.aJson()["zonas"];
        mapaJson["bbox"] = zonas.aJson()["bbox"];
        mapaCargado = true;
        recursos.setMapa(&mapa);
        recursos.setRadioEnganche(RADIO_ENGANCHE_CIUDAD_KM);
        std::cout << "Mapa cargado: " << mapa.cantidadNodos() << " nodos, "
                  << mapa.cantidadAristas() << " calles, " << zonas.todas().size()
                  << " zonas (" << ruta << ").\n";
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

void ServicioOperaciones::configurarAuditoria(const std::string &url) {
    auditoria.configurar(url);
}

json ServicioOperaciones::estadoAuditoria() const {
    return {
        {"activa", auditoria.activa()},
        {"conectada", auditoria.conectada()},
        {"estado", auditoria.estado()},
        {"error", auditoria.ultimoError()},
    };
}

json ServicioOperaciones::obtenerAuditoria(const std::string &tipo,
                                           const std::string &entidad,
                                           const std::string &entidadId,
                                           const std::string &texto, int limite,
                                           int desplazamiento) const {
    return auditoria.consultarEventos(tipo, entidad, entidadId, texto, limite,
                                      desplazamiento);
}

json ServicioOperaciones::resumenAuditoria() const { return auditoria.resumenEventos(); }

std::string ServicioOperaciones::exportarAuditoriaCsv(const std::string &tipo,
                                                      const std::string &entidad,
                                                      const std::string &entidadId,
                                                      const std::string &texto) const {
    return auditoria.exportarCsv(tipo, entidad, entidadId, texto);
}

std::string ServicioOperaciones::zonaDe(double lat, double lng) const {
    if (const ZonaCiudad *zona = zonas.porPunto(lat, lng)) {
        return zona->id;
    }
    return "";
}

std::pair<double, double> ServicioOperaciones::puntoEnZona(const ZonaCiudad &zona) {
    const int total = mapa.cantidadNodos();
    if (total > 0) {
        std::uniform_int_distribution<int> distribucion(0, total - 1);
        for (int intento = 0; intento < 500; ++intento) {
            const NodoVial &nodo = mapa.obtenerNodo(distribucion(rngFlota));
            if (!zona.contiene(nodo.lat, nodo.lng)) {
                continue;
            }
            std::uniform_real_distribution<double> jitter(-0.0004, 0.0004);
            const double lat = nodo.lat + jitter(rngFlota);
            const double lng = nodo.lng + jitter(rngFlota);
            if (zona.contiene(lat, lng)) {
                return {lat, lng};
            }
            return {nodo.lat, nodo.lng};
        }
    }
    return zonas.puntoAleatorioEnZona(zona, rngFlota);
}

json ServicioOperaciones::crearEmergenciaSinBloqueo(const json &datos) {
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

    std::string texto = leerTexto(datos, "texto", clasificacion);
    const std::string transcripcion = leerTexto(datos, "transcripcion", clasificacion);
    if (texto.empty()) texto = transcripcion;
    if (texto.empty()) {
        throw ErrorOperacion(422, "La emergencia no tiene texto ni transcripción.");
    }

    const std::string informe = leerTexto(datos, "informe", clasificacion);
    const std::string justificacion = leerTexto(datos, "justificacion", clasificacion);
    const std::string origen = leerTexto(datos, "origen", clasificacion);
    const std::string origenFinal = origen.empty() ? "texto" : origen;

    bool tieneUbicacion = false;
    bool tieneLatLng = false;
    int x = 0;
    int y = 0;
    double lat = 0.0;
    double lng = 0.0;
    if (datos.contains("lat") && datos.contains("lng") && esNumero(datos["lat"]) &&
        esNumero(datos["lng"])) {
        lat = datos["lat"].get<double>();
        lng = datos["lng"].get<double>();
        if (zonas.tieneBbox() && !zonas.dentroDelMapa(lat, lng)) {
            throw ErrorOperacion(422, "La ubicación está fuera del mapa de la ciudad.");
        }
        tieneUbicacion = true;
        tieneLatLng = true;
        if (zonas.tieneBbox()) {
            const coordenadas conversion = zonas.aCuadricula(lat, lng);
            x = conversion.getX();
            y = conversion.getY();
        }
    } else if (datos.contains("x") && datos.contains("y") && esNumero(datos["x"]) &&
               esNumero(datos["y"])) {
        x = datos["x"].get<int>();
        y = datos["y"].get<int>();
        tieneUbicacion = true;
        if (zonas.tieneBbox()) {
            const auto [latitud, longitud] = zonas.aGeografico(coordenadas(x, y));
            lat = latitud;
            lng = longitud;
        }
    } else if (datos.contains("ubicacion") && datos["ubicacion"].is_object() &&
               datos["ubicacion"].contains("x") && datos["ubicacion"].contains("y")) {
        x = datos["ubicacion"]["x"].get<int>();
        y = datos["ubicacion"]["y"].get<int>();
        tieneUbicacion = true;
        if (zonas.tieneBbox()) {
            const auto [latitud, longitud] = zonas.aGeografico(coordenadas(x, y));
            lat = latitud;
            lng = longitud;
        }
    }
    if (tieneUbicacion && !tieneLatLng && (x < 0 || x > 1000 || y < 0 || y > 1000)) {
        throw ErrorOperacion(422, "Las coordenadas deben estar entre 0 y 1000.");
    }

    const ZonaCiudad *zona = nullptr;
    if (datos.contains("zona") && datos["zona"].is_string()) {
        zona = zonas.porId(datos["zona"].get<std::string>());
    }
    if (zona == nullptr && tieneUbicacion && zonas.tieneBbox()) {
        zona = zonas.porPunto(lat, lng);
    }
    if (departamentos.empty() && zona != nullptr) {
        for (const std::string &depto : zona->departamentos) {
            if (departamentoValido(depto)) {
                departamentos.push_back(depto);
            }
        }
    }
    if (departamentos.empty()) {
        throw ErrorOperacion(422, "La emergencia no tiene departamentos válidos.");
    }

    double confianza = leerDouble(datos, "confianza", clasificacion, -1.0);
    if (confianza >= 0.0) {
        confianza = std::max(0.0, std::min(1.0, confianza));
    }

    ++contador;
    const std::string id = "EMG-" + std::to_string(contador);
    const std::string reporteId = leerTexto(datos, "reporte_id", clasificacion);
    const std::string fecha = leerTexto(datos, "fecha", clasificacion);
    const std::string reporteFinal = reporteId.empty() ? id : reporteId;
    const std::string fechaFinal =
        fecha.empty() ? GeneradorDatos::fechaHoraActual() : fecha;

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
    const std::string proveedor = leerTexto(datos, "proveedor", clasificacion);
    const std::string modelo = leerTexto(datos, "modelo", clasificacion);
    emergencia.setProveedor(proveedor.empty() ? "panel" : proveedor);
    emergencia.setModelo(modelo);
    emergencia.setAdvertencia(informe);
    emergencia.setTelefonoReportante(generador.generarTelefono());
    emergencia.setFechaHora(fechaFinal);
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
    registro.reporteId = reporteFinal;
    registro.informe = informe;
    registro.justificacion = justificacion;
    registro.origen = origenFinal;
    registro.tieneUbicacion = tieneUbicacion;
    registro.zonaId = zona != nullptr ? zona->id : "";
    registro.zonaNombre = zona != nullptr ? zona->nombre : "";
    registro.simulada = origenFinal == "simulacion";
    registros[id] = registro;

    const json item = aJson(registros[id]);
    auditoria.guardarEmergencia(item);
    auditoria.registrar(
        registro.simulada ? "simulacion" : "panel", "emergencia.creada",
        "emergencia", id, item, severidad,
        "Se registró la emergencia " + id + " con severidad " +
            std::to_string(severidad) + " en " +
            (registro.zonaNombre.empty() ? "una zona sin nombre" : registro.zonaNombre) +
            ".");
    return item;
}

json ServicioOperaciones::crearEmergencia(const json &datos) {
    std::lock_guard<std::mutex> bloqueo(mutex);
    return crearEmergenciaSinBloqueo(datos);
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
        // Si el auto-despacho ya envió una unidad, el operador puede cerrar la
        // atención en ese instante sin esperar a que termine la ruta.
        if (recursos.atencionActiva(id, normalizado)) {
            std::string idUnidad;
            recursos.finalizarAtencion(id, normalizado, idUnidad);
            registro.atenciones[normalizado] = true;
            if (registro.unidad == idUnidad) {
                registro.unidad.clear();
            }
            const json item = aJson(registro);
            auditoria.guardarEmergencia(item);
            auditoria.eliminarAtencion(id, normalizado, false);
            auditoria.registrar("panel", "emergencia.atendida", "emergencia", id,
                                item, registro.emergencia.getSeveridad(),
                                "Se cerró manualmente la atención de la emergencia " + id +
                                    " en " + normalizado + ".");
            return item;
        }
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

            auto devolverACola = [&]() {
                Usuario pendiente(registro.emergencia.getUbicacion(),
                                  registro.emergencia.getTelefonoReportante(),
                                  registro.emergencia.getSeveridad(), normalizado);
                pendiente.setId(id);
                gestor.registrarUsuario(pendiente);
            };

            try {
                if (registro.tieneUbicacion) {
                    resultado = recursos.asignarUnidadVial(usuario, idUnidad, rutaUnidad, etaMin);
                }
            } catch (...) {
                devolverACola();
                throw;
            }
            if (resultado == ResultadoAsignacion::SinRutaVial) {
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
        }
        registro.atenciones[normalizado] = true;
    } else {
        if (recursos.atencionActiva(id, normalizado)) {
            std::string idUnidad;
            recursos.finalizarAtencion(id, normalizado, idUnidad);
            if (registro.unidad == idUnidad) {
                registro.unidad.clear();
                registro.ruta = Ruta();
                registro.etaMin = -1.0;
            }
            registro.atenciones[normalizado] = false;
            Usuario usuario(registro.emergencia.getUbicacion(),
                            registro.emergencia.getTelefonoReportante(),
                            registro.emergencia.getSeveridad(), normalizado);
            usuario.setId(id);
            gestor.registrarUsuario(usuario);
            const json item = aJson(registro);
            auditoria.guardarEmergencia(item);
            auditoria.eliminarAtencion(id, normalizado, true);
            auditoria.registrar("panel", "emergencia.reabierta", "emergencia", id,
                                item, registro.emergencia.getSeveridad(),
                                "Se reabrió la emergencia " + id + " en " + normalizado + ".");
            return item;
        }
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

    const json item = aJson(registro);
    auditoria.guardarEmergencia(item);
    if (atendida && !registro.unidad.empty()) {
        auditoria.guardarAtencion(atencionAJson(
            id, normalizado, registro.unidad, "resuelta", registro.etaMin,
            registro.ruta, true));
    }
    auditoria.registrar(atendida ? "panel" : "panel",
                        atendida ? "emergencia.atendida" : "emergencia.reabierta",
                        "emergencia", id, item, registro.emergencia.getSeveridad());
    if (!registro.unidad.empty()) {
        for (const UnidadVista &unidad : recursos.listarUnidades()) {
            if (unidad.id == registro.unidad) {
                const json unidadJson = unidadAJson(unidad);
                auditoria.guardarUnidad(unidadJson);
                auditoria.registrar("core", "unidad.asignada", "unidad", unidad.id,
                                    unidadJson, registro.emergencia.getSeveridad());
                break;
            }
        }
    }
    return item;
}

json ServicioOperaciones::registrarUnidad(const std::string &departamento,
                                          const std::string &id, int x, int y,
                                          double efectividad, double velocidad,
                                          double lat, double lng) {
    std::lock_guard<std::mutex> bloqueo(mutex);
    const std::string normalizado = normalizarDepartamento(departamento);
    if (!departamentoValido(normalizado)) {
        throw ErrorOperacion(422, "Departamento inválido.");
    }
    if (id.empty()) {
        throw ErrorOperacion(422, "La unidad debe tener un identificador.");
    }
    if (!std::isfinite(velocidad) || velocidad <= 0.0) {
        throw ErrorOperacion(422, "La velocidad debe ser un número finito mayor que cero.");
    }

    const bool tieneLatLng = lat != -1.0 && lng != -1.0;
    if (tieneLatLng && zonas.tieneBbox()) {
        if (!zonas.dentroDelMapa(lat, lng)) {
            throw ErrorOperacion(422, "La ubicación de la unidad está fuera del mapa.");
        }
        const coordenadas conversion = zonas.aCuadricula(lat, lng);
        x = conversion.getX();
        y = conversion.getY();
    }
    if (x < 0 || x > 1000 || y < 0 || y > 1000) {
        throw ErrorOperacion(422, "Las coordenadas deben estar entre 0 y 1000.");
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
            const json item = unidadAJson(unidad);
            auditoria.guardarUnidad(item);
            auditoria.registrar("panel", "unidad.registrada", "unidad", id, item, 0,
                                "Se registró la unidad " + id + " en " +
                                    normalizado + ".");
            return item;
        }
    }
    throw ErrorOperacion(500, "La unidad se registró pero no se pudo leer.");
}

json ServicioOperaciones::listarUnidades() const {
    std::lock_guard<std::mutex> bloqueo(mutex);
    json unidades = json::array();
    for (const UnidadVista &unidad : recursos.listarUnidades()) {
        unidades.push_back(unidadAJson(unidad));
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
    for (const UnidadVista &unidad : recursos.listarUnidades()) {
        if (unidad.id == id) {
            const json item = unidadAJson(unidad);
            auditoria.guardarUnidad(item);
            auditoria.registrar("panel", "unidad.liberada", "unidad", id, item, 0,
                                "Se liberó manualmente la unidad " + id + ".");
            break;
        }
    }
    return true;
}

void ServicioOperaciones::guardarUnidadesSinBloqueo() const {
    if (unidadesFile.empty()) {
        return;
    }
    json documento;
    documento["unidades"] = json::array();
    for (const UnidadVista &unidad : recursos.listarUnidades()) {
        json item = {
            {"id", unidad.id},
            {"departamento", unidad.departamento},
            {"x", unidad.x},
            {"y", unidad.y},
            {"efectividad", unidad.efectividad},
            {"velocidad", unidad.velocidad},
        };
        if (zonas.tieneBbox()) {
            const auto [lat, lng] = zonas.aGeografico(coordenadas(unidad.x, unidad.y));
            item["lat"] = lat;
            item["lng"] = lng;
            if (const ZonaCiudad *zona = zonas.porPunto(lat, lng)) {
                item["zona"] = zona->id;
            }
        }
        documento["unidades"].push_back(item);
    }
    std::ofstream archivo(unidadesFile);
    if (!archivo) {
        std::cerr << "No se pudo guardar el archivo de unidades: " << unidadesFile
                  << "\n";
        return;
    }
    archivo << documento.dump(2) << "\n";
}

json ServicioOperaciones::guardarEncuesta(const json &datos) {
    json item = {
        {"id", datos.value("id", "")},
        {"telefonoUsuario", datos.value("telefonoUsuario", "")},
        {"departamento", datos.value("departamento", "")},
        {"calificacion", datos.value("calificacion", 5)},
        {"comentario", datos.value("comentario", "")},
        {"emergencia_id", datos.value("emergencia_id", "")},
    };
    auditoria.guardarEncuesta(item);
    auditoria.registrar("panel", "encuesta.creada", "encuesta", item.value("id", ""),
                        item, 0);
    return item;
}

bool ServicioOperaciones::eliminarEncuesta(const std::string &id) {
    const bool ok = auditoria.eliminarEncuesta(id);
    if (ok) {
        auditoria.registrar("panel", "encuesta.eliminada", "encuesta", id,
                            {{"id", id}}, 0);
    }
    return ok;
}

json ServicioOperaciones::listarEncuestas() const {
    return auditoria.cargarEncuestas();
}

json ServicioOperaciones::generarEmergencias(int cantidad, const std::string &zona) {
    json generadas = json::array();
    const int total = std::max(0, std::min(500, cantidad));
    for (int i = 0; i < total; ++i) {
        if (!mapaCargado) {
            break;
        }
        json datos = simulador.generar(zonas, mapa, zona);
        if (!datos.is_object() || datos.empty()) {
            break;
        }
        try {
            generadas.push_back(crearEmergencia(datos));
        } catch (const std::exception &excepcion) {
            auditoria.registrar("simulacion", "simulacion.error", "emergencia", "",
                                {{"mensaje", excepcion.what()}}, 0);
            break;
        }
    }
    simGeneradas += static_cast<long long>(generadas.size());
    auditoria.registrar("simulacion", "simulacion.paso", "simulacion", "",
                        {{"generadas", generadas.size()}, {"zona", zona}}, 0);
    return {{"generadas", generadas.size()}, {"emergencias", generadas}};
}

void ServicioOperaciones::hiloSimulacion() {
    while (!simDetener.load()) {
        const int intervalo = simIntervalo.load();
        for (int decima = 0; decima < intervalo * 10 && !simDetener.load(); ++decima) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        if (simDetener.load()) {
            break;
        }
        try {
            generarEmergencias(1);
        } catch (const std::exception &excepcion) {
            auditoria.registrar("simulacion", "simulacion.error", "simulacion", "",
                                {{"mensaje", excepcion.what()}}, 0);
        }
    }
    simActiva.store(false);
}

json ServicioOperaciones::iniciarSimulacion(int intervaloSegundos) {
    std::lock_guard<std::mutex> bloqueo(simMutex);
    if (simActiva.load()) {
        return estadoSimulacion();
    }
    if (simHilo.joinable()) {
        simHilo.join();
    }
    simIntervalo.store(std::max(5, std::min(3600, intervaloSegundos)));
    simDetener.store(false);
    simActiva.store(true);
    simInicioEpoch.store(static_cast<long long>(std::time(nullptr)));
    simHilo = std::thread([this]() { hiloSimulacion(); });
    auditoria.registrar("panel", "simulacion.iniciada", "simulacion", "",
                        {{"intervalo_seg", simIntervalo.load()}}, 0);
    return estadoSimulacion();
}

json ServicioOperaciones::detenerSimulacion() {
    simDetener.store(true);
    if (simHilo.joinable()) {
        if (simHilo.get_id() == std::this_thread::get_id()) {
            simHilo.detach();
        } else {
            simHilo.join();
        }
    }
    if (simActiva.load()) {
        simActiva.store(false);
        auditoria.registrar("panel", "simulacion.detenida", "simulacion", "",
                            {{"generadas", simGeneradas.load()}}, 0);
    }
    return estadoSimulacion();
}

json ServicioOperaciones::estadoSimulacion() const {
    json estado;
    {
        std::lock_guard<std::mutex> bloqueo(mutex);
        estado = {
            {"activa", simActiva.load()},
            {"intervalo_seg", simIntervalo.load()},
            {"generadas", simGeneradas.load()},
            {"inicio", fechaHoraDesdeEpoch(simInicioEpoch.load())},
            {"emergencias", registros.size()},
        };
    }
    estado["zonas"] = zonas.todas().size();
    estado["auditoria"] = estadoAuditoria();
    return estado;
}

void ServicioOperaciones::despacharSinBloqueo() {
    if (!mapaCargado) {
        return;
    }

    std::vector<std::pair<std::string, Registro *>> pendientes;
    for (auto &par : registros) {
        if (par.second.tieneUbicacion) {
            pendientes.emplace_back(par.first, &par.second);
        }
    }
    std::sort(pendientes.begin(), pendientes.end(),
              [](const auto &izquierda, const auto &derecha) {
                  const Registro &a = *izquierda.second;
                  const Registro &b = *derecha.second;
                  if (a.emergencia.getSeveridad() != b.emergencia.getSeveridad()) {
                      return a.emergencia.getSeveridad() < b.emergencia.getSeveridad();
                  }
                  if (a.emergencia.getFechaHora() != b.emergencia.getFechaHora()) {
                      return a.emergencia.getFechaHora() < b.emergencia.getFechaHora();
                  }
                  return izquierda.first < derecha.first;
              });

    for (const auto &par : pendientes) {
        const std::string &id = par.first;
        Registro &registro = *par.second;
        for (const std::string &departamento :
             registro.emergencia.getDepartamentos()) {
            if (registro.atenciones[departamento] ||
                recursos.atencionActiva(id, departamento)) {
                continue;
            }

            Usuario usuario(registro.emergencia.getUbicacion(),
                            registro.emergencia.getTelefonoReportante(),
                            registro.emergencia.getSeveridad(), departamento);
            usuario.setId(id);

            Usuario extraido;
            if (!gestor.atenderPorId(departamento, id, extraido)) {
                continue; // ya no está en la cola de ese departamento
            }

            std::string idUnidad;
            Ruta ruta;
            double etaMin = -1.0;
            ResultadoAsignacion resultado = ResultadoAsignacion::SinRutaVial;
            try {
                resultado = recursos.asignarUnidadVial(usuario, idUnidad, ruta, etaMin);
            } catch (const std::exception &) {
                gestor.registrarUsuario(usuario);
                continue;
            }
            if (resultado == ResultadoAsignacion::SinRutaVial) {
                // Último recurso para que ninguna crisis quede sin atender: se
                // asigna la mejor unidad libre por distancia directa. El panel
                // dibuja una línea simple entre la unidad y la emergencia.
                std::string idDirecto;
                if (recursos.asignarUnidad(usuario, idDirecto)) {
                    idUnidad = idDirecto;
                    ruta = Ruta();
                    etaMin = -1.0;
                    resultado = ResultadoAsignacion::Asignada;
                }
            }
            if (resultado != ResultadoAsignacion::Asignada) {
                gestor.registrarUsuario(usuario);
                continue;
            }

            if (registro.unidad.empty()) {
                registro.unidad = idUnidad;
            }
            registro.ruta = ruta;
            registro.etaMin = etaMin;
            ++autoDespachos;

            const json item = aJson(registro);
            auditoria.guardarEmergencia(item);
            auditoria.guardarAtencion(atencionAJson(
                id, departamento, idUnidad, "en_camino", etaMin, ruta, false));
            auditoria.registrar(
                "automatizacion", "despacho.asignado", "emergencia", id, item,
                registro.emergencia.getSeveridad(),
                "Se asignó la unidad " + idUnidad + " a la emergencia " + id +
                    " para " + departamento + ".");
            for (const UnidadVista &unidad : recursos.listarUnidades()) {
                if (unidad.id == idUnidad) {
                    const json unidadJson = unidadAJson(unidad);
                    auditoria.guardarUnidad(unidadJson);
                    auditoria.registrar(
                        "automatizacion", "unidad.despachada", "unidad", idUnidad,
                        unidadJson, registro.emergencia.getSeveridad(),
                        "La unidad " + idUnidad + " salió hacia la emergencia " + id + ".");
                    break;
                }
            }
        }
    }
}

void ServicioOperaciones::resolverSinBloqueo(double minutos) {
    const std::vector<AtencionCompletada> completadas =
        recursos.avanzarTiempoConEventos(minutos);
    for (const AtencionCompletada &completada : completadas) {
        auto it = registros.find(completada.idUsuario);
        if (it == registros.end()) {
            continue;
        }
        Registro &registro = it->second;
        if (registro.atenciones[completada.departamento]) {
            continue;
        }
        registro.atenciones[completada.departamento] = true;
        if (registro.unidad == completada.idUnidad) {
            registro.unidad.clear();
        }
        ++autoResueltas;

        const json item = aJson(registro);
        auditoria.guardarEmergencia(item);
        auditoria.guardarAtencion(atencionAJson(
            completada.idUsuario, completada.departamento, completada.idUnidad,
            "resuelta", registro.etaMin, registro.ruta, true));
        auditoria.registrar(
            "automatizacion", "atencion.resuelta", "emergencia",
            completada.idUsuario, item, registro.emergencia.getSeveridad(),
            "La unidad " + completada.idUnidad + " terminó de atender la emergencia " +
                completada.idUsuario + " en " + completada.departamento + ".");
        for (const UnidadVista &unidad : recursos.listarUnidades()) {
            if (unidad.id == completada.idUnidad) {
                const json unidadJson = unidadAJson(unidad);
                auditoria.guardarUnidad(unidadJson);
                auditoria.registrar(
                    "automatizacion", "unidad.liberada", "unidad",
                    completada.idUnidad, unidadJson, registro.emergencia.getSeveridad(),
                    "La unidad " + completada.idUnidad + " quedó disponible después de " +
                        completada.idUsuario + ".");
                break;
            }
        }
    }
}

json ServicioOperaciones::estadoAutomatizacionSinBloqueo() const {
    const std::vector<AtencionVista> atenciones = recursos.listarAtencionesActivas();
    int enCamino = 0;
    int atendiendo = 0;
    for (const AtencionVista &atencion : atenciones) {
        if (atencion.estado == EstadoAtencion::EnCamino) {
            ++enCamino;
        } else {
            ++atendiendo;
        }
    }
    int pendientes = 0;
    for (const auto &par : registros) {
        bool terminada = true;
        for (const std::string &departamento :
             par.second.emergencia.getDepartamentos()) {
            const auto atencion = par.second.atenciones.find(departamento);
            if (atencion == par.second.atenciones.end() || !atencion->second) {
                terminada = false;
                break;
            }
        }
        if (!terminada) {
            ++pendientes;
        }
    }
    json enCola = json::object();
    for (const std::string &departamento : DEPARTAMENTOS) {
        enCola[departamento] = gestor.listarUsuarios(departamento).size();
    }
    return {
        {"activa", autoActiva.load()},
        {"minutos_por_segundo", autoMinutosPorSegundo.load()},
        {"despachos_activos", atenciones.size()},
        {"en_camino", enCamino},
        {"atendiendo", atendiendo},
        {"despachos", autoDespachos.load()},
        {"resueltas", autoResueltas.load()},
        {"emergencias", registros.size()},
        {"pendientes", pendientes},
        {"en_cola", enCola},
    };
}

json ServicioOperaciones::pasoAutomatizacion(double minutos) {
    std::lock_guard<std::mutex> bloqueo(mutex);
    resolverSinBloqueo(std::max(0.0, minutos));
    despacharSinBloqueo();
    recursos.actualizarPosiciones();
    return estadoAutomatizacionSinBloqueo();
}

void ServicioOperaciones::hiloAutomatizacion() {
    while (!autoDetener.load()) {
        for (int decima = 0; decima < 10 && !autoDetener.load(); ++decima) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        if (autoDetener.load()) {
            break;
        }
        try {
            pasoAutomatizacion(autoMinutosPorSegundo.load());
        } catch (const std::exception &excepcion) {
            auditoria.registrar("automatizacion", "automatizacion.error",
                                "automatizacion", "",
                                {{"mensaje", excepcion.what()}}, 0);
        }
    }
    autoActiva.store(false);
}

json ServicioOperaciones::iniciarAutomatizacion(double minutosPorSegundo) {
    std::lock_guard<std::mutex> bloqueo(autoMutex);
    autoMinutosPorSegundo.store(
        std::max(0.05, std::min(60.0, minutosPorSegundo)));
    if (autoActiva.load()) {
        return estadoAutomatizacion();
    }
    if (autoHilo.joinable()) {
        autoHilo.join();
    }
    autoDetener.store(false);
    autoActiva.store(true);
    autoHilo = std::thread([this]() { hiloAutomatizacion(); });
    auditoria.registrar("panel", "automatizacion.iniciada", "automatizacion", "",
                        {{"minutos_por_segundo", autoMinutosPorSegundo.load()}}, 0);
    return estadoAutomatizacion();
}

json ServicioOperaciones::detenerAutomatizacion() {
    autoDetener.store(true);
    if (autoHilo.joinable()) {
        if (autoHilo.get_id() == std::this_thread::get_id()) {
            autoHilo.detach();
        } else {
            autoHilo.join();
        }
    }
    if (autoActiva.load()) {
        autoActiva.store(false);
        auditoria.registrar("panel", "automatizacion.detenida", "automatizacion", "",
                            {{"resueltas", autoResueltas.load()}}, 0);
    }
    return estadoAutomatizacion();
}

json ServicioOperaciones::estadoAutomatizacion() const {
    std::lock_guard<std::mutex> bloqueo(mutex);
    return estadoAutomatizacionSinBloqueo();
}

json ServicioOperaciones::regenerarFlota(int unidadesPorDepartamento, bool persistir) {
    std::lock_guard<std::mutex> bloqueo(mutex);
    if (!mapaCargado) {
        throw ErrorOperacion(503, "No hay mapa cargado para ubicar la flota.");
    }
    const int cantidad = std::max(1, std::min(20, unidadesPorDepartamento));
    auditoria.marcarAtencionesInterrumpidas();
    recursos = GestorRecursos();
    recursos.setMapa(&mapa);
    recursos.setRadioEnganche(RADIO_ENGANCHE_CIUDAD_KM);

    // Al cambiar la flota se pierden las atenciones activas: se reconstruye la
    // cola con todo lo que sigue pendiente para que el auto-despacho lo retome.
    gestor = GestorDepartamentos();
    for (const auto &par : registros) {
        const Registro &registro = par.second;
        for (const std::string &departamento :
             registro.emergencia.getDepartamentos()) {
            const auto atencion = registro.atenciones.find(departamento);
            if (atencion != registro.atenciones.end() && atencion->second) {
                continue;
            }
            Usuario usuario(registro.emergencia.getUbicacion(),
                            registro.emergencia.getTelefonoReportante(),
                            registro.emergencia.getSeveridad(), departamento);
            usuario.setId(par.first);
            gestor.registrarUsuario(usuario);
        }
    }

    for (const std::string &departamento : DEPARTAMENTOS) {
        const std::string prefijo = PREFIJO_DEPARTAMENTO(departamento);
        for (int i = 0; i < cantidad; ++i) {
            const ZonaCiudad *zona = zonas.zonaPonderada(rngFlota, departamento);
            if (zona == nullptr) {
                continue;
            }
            const auto [lat, lng] = puntoEnZona(*zona);
            const coordenadas ubicacion =
                zonas.aCuadricula(lat, lng);
            std::uniform_real_distribution<double> efectividad(0.62, 0.96);
            const int velocidad = 38 + (i % 4) * 4;
            const std::string id = prefijo + "-" +
                                   (i + 1 < 10 ? "0" : "") + std::to_string(i + 1);
            try {
                recursos.registrarUnidad(departamento, id, efectividad(rngFlota),
                                         static_cast<double>(velocidad), ubicacion);
            } catch (const std::exception &) {
            }
        }
    }
    if (persistir) {
        guardarUnidadesSinBloqueo();
    }

    json unidades = json::array();
    for (const UnidadVista &unidad : recursos.listarUnidades()) {
        const json item = unidadAJson(unidad);
        unidades.push_back(item);
        auditoria.guardarUnidad(item);
    }
    auditoria.registrar("panel", "flota.regenerada", "flota", "",
                        {{"unidades", unidades.size()}}, 0);
    return {{"unidades", unidades}};
}

json ServicioOperaciones::inicializarOperacion(int unidadesPorDepartamento,
                                               int emergenciasIniciales) {
    reiniciar();
    const json flota = regenerarFlota(unidadesPorDepartamento, true);
    const json emergencias = generarEmergencias(emergenciasIniciales);
    auditoria.registrar("panel", "operacion.inicializada", "sistema", "",
                        {{"unidades", flota["unidades"].size()},
                         {"emergencias", emergencias["generadas"]}},
                        0);
    return {{"unidades", flota["unidades"]}, {"emergencias", emergencias["emergencias"]},
            {"generadas", emergencias["generadas"]}};
}

void ServicioOperaciones::reiniciar() {
    std::lock_guard<std::mutex> bloqueo(mutex);
    registros.clear();
    contador = 1000;
    gestor = GestorDepartamentos();
    recursos = GestorRecursos();
    autoDespachos.store(0);
    autoResueltas.store(0);
    if (mapaCargado) {
        recursos.setMapa(&mapa);
        recursos.setRadioEnganche(RADIO_ENGANCHE_CIUDAD_KM);
    }
    cargarUnidadesSinBloqueo(unidadesFile);
    auditoria.limpiarEstado();
    auditoria.registrar("panel", "sistema.reiniciado", "sistema", "", json::object(), 0);
}

json ServicioOperaciones::cargarEstadoDesdeBD() {
    auditoria.marcarAtencionesInterrumpidas();
    json emergencias = auditoria.cargarEmergencias();
    json unidades = auditoria.cargarUnidades();
    if (emergencias.empty() && unidades.empty()) {
        return {{"cargado", false}};
    }

    std::lock_guard<std::mutex> bloqueo(mutex);
    registros.clear();
    gestor = GestorDepartamentos();
    for (const json &item : emergencias) {
        rehidratarEmergencia(item);
    }
    if (!unidades.empty()) {
        recursos = GestorRecursos();
        if (mapaCargado) {
            recursos.setMapa(&mapa);
            recursos.setRadioEnganche(RADIO_ENGANCHE_CIUDAD_KM);
        }
        for (const json &item : unidades) {
            const std::string departamento =
                normalizarDepartamento(item.value("departamento", ""));
            if (!departamentoValido(departamento)) {
                continue;
            }
            const int x = item.value("x", 0);
            const int y = item.value("y", 0);
            if (x < 0 || x > 1000 || y < 0 || y > 1000) {
                continue;
            }
            try {
                // Las atenciones activas se marcaron como interrumpidas antes de
                // cargar; por eso todas las unidades arrancan disponibles y el
                // auto-despacho las vuelve a asignar.
                recursos.registrarUnidad(departamento, item.value("id", ""),
                                         item.value("efectividad", 1.0),
                                         item.value("velocidad", 30.0),
                                         coordenadas(x, y));
            } catch (const std::exception &) {
            }
        }
    }
    return {{"cargado", true}, {"emergencias", emergencias.size()},
            {"unidades", unidades.size()}};
}

void ServicioOperaciones::rehidratarEmergencia(const json &item) {
    auto textoSeguro = [&item](const char *clave, const std::string &defecto = "") {
        if (!item.contains(clave) || item[clave].is_null() || !item[clave].is_string()) {
            return defecto;
        }
        return item[clave].get<std::string>();
    };
    const std::string id = textoSeguro("id");
    if (id.empty()) {
        return;
    }
    Emergencia emergencia;
    emergencia.setId(id);
    emergencia.setTexto(textoSeguro("texto"));
    emergencia.setTranscripcion(textoSeguro("transcripcion"));
    const int severidad = item.value("severidad", 3);
    emergencia.setSeveridad(severidad);
    emergencia.setSeveridadEtiqueta(textoSeguro("severidad_etiqueta", "Media"));
    std::vector<std::string> departamentos;
    if (item.contains("departamentos") && item["departamentos"].is_array()) {
        for (const json &depto : item["departamentos"]) {
            if (depto.is_string()) {
                departamentos.push_back(depto.get<std::string>());
            }
        }
    }
    emergencia.setDepartamentoPrincipal(departamentos.empty() ? "" : departamentos.front());
    emergencia.setDepartamentos(departamentos);
    emergencia.setConfianza(item.contains("confianza") && !item["confianza"].is_null()
                                ? item["confianza"].get<double>()
                                : -1.0);
    emergencia.setRequiereRevision(emergencia.getConfianza() >= 0.0 &&
                                   emergencia.getConfianza() < 0.55);
    emergencia.setProveedor(textoSeguro("proveedor"));
    emergencia.setModelo(textoSeguro("modelo"));
    emergencia.setTelefonoReportante(textoSeguro("telefono"));
    emergencia.setFechaHora(textoSeguro("fecha"));
    const bool tieneUbicacion =
        item.contains("x") && !item["x"].is_null() && item.contains("y") &&
        !item["y"].is_null();
    if (tieneUbicacion) {
        emergencia.setUbicacion(coordenadas(item["x"].get<int>(), item["y"].get<int>()));
    }

    Registro registro;
    registro.emergencia = emergencia;
    registro.reporteId = textoSeguro("reporte_id", id);
    registro.informe = textoSeguro("informe");
    registro.justificacion = textoSeguro("justificacion");
    registro.origen = textoSeguro("origen", "panel");
    registro.tieneUbicacion = tieneUbicacion;
    registro.zonaId = textoSeguro("zona");
    registro.zonaNombre = textoSeguro("zona_nombre");
    if (registro.zonaNombre.empty() && !registro.zonaId.empty()) {
        if (const ZonaCiudad *zona = zonas.porId(registro.zonaId)) {
            registro.zonaNombre = zona->nombre;
        }
    }
    registro.simulada = item.value("simulada", false);
    if (item.contains("unidad") && !item["unidad"].is_null()) {
        registro.unidad = item["unidad"].get<std::string>();
    }
    if (item.contains("eta_min") && !item["eta_min"].is_null()) {
        registro.etaMin = item["eta_min"].get<double>();
    }
    if (item.contains("ruta") && item["ruta"].is_object()) {
        const json &ruta = item["ruta"];
        registro.ruta.distanciaKm =
            ruta.contains("distancia_km") && !ruta["distancia_km"].is_null()
                ? ruta["distancia_km"].get<double>()
                : 0.0;
        if (ruta.contains("nodos") && ruta["nodos"].is_array()) {
            for (const json &nodo : ruta["nodos"]) {
                if (nodo.is_number_integer()) {
                    registro.ruta.nodos.push_back(nodo.get<int>());
                }
            }
        }
        if (ruta.contains("puntos") && ruta["puntos"].is_array()) {
            for (const json &punto : ruta["puntos"]) {
                if (punto.is_array() && punto.size() == 2) {
                    registro.ruta.puntos.push_back(
                        PuntoRuta{punto[0].get<double>(), punto[1].get<double>()});
                }
            }
        }
    }
    if (item.contains("atenciones") && item["atenciones"].is_object()) {
        for (auto it = item["atenciones"].begin(); it != item["atenciones"].end(); ++it) {
            registro.atenciones[it.key()] = it.value().get<bool>();
        }
    }
    // Si la emergencia quedó pendiente, el auto-despacho la vuelve a asignar con
    // una unidad libre; no se conserva una asignación vieja sin atención activa.
    bool pendiente = false;
    for (const std::string &departamento : departamentos) {
        const auto atencion = registro.atenciones.find(departamento);
        if (atencion == registro.atenciones.end() || !atencion->second) {
            pendiente = true;
            break;
        }
    }
    if (pendiente) {
        registro.unidad.clear();
        registro.ruta = Ruta();
        registro.etaMin = -1.0;
    }
    registros[id] = registro;

    if (severidad >= 1 && severidad <= 5) {
        for (const std::string &departamento : departamentos) {
            const auto atencion = registro.atenciones.find(departamento);
            if (atencion != registro.atenciones.end() && atencion->second) {
                continue;
            }
            Usuario usuario(emergencia.getUbicacion(),
                            emergencia.getTelefonoReportante(), severidad,
                            departamento);
            usuario.setId(id);
            gestor.registrarUsuario(usuario);
        }
    }
    if (id.rfind("EMG-", 0) == 0) {
        try {
            const int numero = std::stoi(id.substr(4));
            contador = std::max(contador, numero);
        } catch (const std::exception &) {
        }
    }
}
