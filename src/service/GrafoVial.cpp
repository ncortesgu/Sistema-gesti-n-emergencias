#include "service/GrafoVial.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <queue>
#include <stdexcept>
#include <utility>

namespace {
constexpr double PI = 3.14159265358979323846;
constexpr double RADIO_TIERRA_KM = 6371.0088;
constexpr double INFINITO = std::numeric_limits<double>::infinity();

double aRadianes(double grados) { return grados * PI / 180.0; }

bool latLngValidos(double lat, double lng) {
    return std::isfinite(lat) && std::isfinite(lng) && lat >= -90.0 && lat <= 90.0 &&
           lng >= -180.0 && lng <= 180.0;
}
} // namespace

bool ResultadoDijkstra::alcanzable(int nodo) const {
    return nodo >= 0 && nodo < static_cast<int>(costo.size()) && costo[nodo] != INFINITO;
}

double GrafoVial::distanciaHaversineKm(double lat1, double lng1, double lat2, double lng2) {
    if (!std::isfinite(lat1) || !std::isfinite(lng1) || !std::isfinite(lat2) ||
        !std::isfinite(lng2)) {
        throw std::invalid_argument("Las coordenadas deben ser números finitos.");
    }
    const double dLat = aRadianes(lat2 - lat1);
    const double dLng = aRadianes(lng2 - lng1);
    const double a = std::sin(dLat / 2) * std::sin(dLat / 2) +
                     std::cos(aRadianes(lat1)) * std::cos(aRadianes(lat2)) *
                         std::sin(dLng / 2) * std::sin(dLng / 2);
    // Por redondeo `a` puede salir apenas fuera de [0, 1] (por ejemplo en puntos casi
    // opuestos del planeta) y asin(raíz de a) daría NaN.
    const double acotado = std::min(1.0, std::max(0.0, a));
    return 2.0 * RADIO_TIERRA_KM * std::asin(std::sqrt(acotado));
}

double GrafoVial::costoKm(const AristaVial &tramo) { return tramo.km; }

FuncionCosto GrafoVial::costoTiempoMin(double velocidadKmH) {
    if (!std::isfinite(velocidadKmH) || velocidadKmH <= 0.0) {
        throw std::invalid_argument("La velocidad de la unidad debe ser finita y mayor que cero.");
    }
    return [velocidadKmH](const AristaVial &tramo) {
        // La unidad no puede ir más rápido que el límite de la calle.
        double velocidad = velocidadKmH;
        if (tramo.velMaxKmH > 0.0 && tramo.velMaxKmH < velocidad) {
            velocidad = tramo.velMaxKmH;
        }
        return 60.0 * tramo.km / velocidad;
    };
}

void GrafoVial::validarNodo(int id) const {
    if (id < 0 || id >= static_cast<int>(nodos.size())) {
        throw std::out_of_range("Nodo inexistente en el grafo vial: " + std::to_string(id));
    }
}

int GrafoVial::agregarNodo(const std::string &nombre, double lat, double lng, int x, int y) {
    if (!latLngValidos(lat, lng)) {
        throw std::invalid_argument("Coordenadas inválidas para el nodo '" + nombre +
                                    "': lat debe estar en [-90, 90] y lng en [-180, 180].");
    }
    if (x < 0 || x > 1000 || y < 0 || y > 1000) {
        throw std::invalid_argument("El nodo '" + nombre +
                                    "' debe quedar dentro de la cuadrícula 0-1000.");
    }
    const int id = static_cast<int>(nodos.size());
    nodos.push_back(NodoVial{id, nombre, lat, lng, x, y});
    adyacencia.emplace_back();
    return id;
}

void GrafoVial::agregarArista(int a, int b, double km) {
    OpcionesCalle opciones;
    opciones.km = km;
    agregarArista(a, b, opciones);
}

void GrafoVial::agregarArista(int a, int b, const OpcionesCalle &opciones) {
    validarNodo(a);
    validarNodo(b);
    if (a == b) {
        throw std::invalid_argument("Una calle no puede unir un nodo consigo mismo.");
    }
    if (!std::isfinite(opciones.km)) {
        throw std::invalid_argument("La longitud de la calle debe ser un número finito.");
    }
    if (!std::isfinite(opciones.velMaxKmH) || opciones.velMaxKmH < 0.0) {
        throw std::invalid_argument(
            "El límite de velocidad debe ser finito y no negativo (0 = sin límite).");
    }
    for (const PuntoRuta &punto : opciones.geometria) {
        if (!latLngValidos(punto.lat, punto.lng)) {
            throw std::invalid_argument("Hay un punto del trazado con coordenadas inválidas.");
        }
    }

    double km = opciones.km;
    if (km <= 0.0) {
        // Longitud del trazado completo: a -> puntos intermedios -> b.
        double total = 0.0;
        double latPrevia = nodos[a].lat;
        double lngPrevia = nodos[a].lng;
        for (const PuntoRuta &punto : opciones.geometria) {
            total += distanciaHaversineKm(latPrevia, lngPrevia, punto.lat, punto.lng);
            latPrevia = punto.lat;
            lngPrevia = punto.lng;
        }
        total += distanciaHaversineKm(latPrevia, lngPrevia, nodos[b].lat, nodos[b].lng);
        km = total;
    }

    // Cada sentido guarda el trazado en su propio orden.
    adyacencia[a].push_back(AristaVial{b, km, opciones.velMaxKmH, opciones.geometria});
    if (opciones.dobleSentido) {
        adyacencia[b].push_back(
            AristaVial{a, km, opciones.velMaxKmH,
                       std::vector<PuntoRuta>(opciones.geometria.rbegin(), opciones.geometria.rend())});
    }
    calles.push_back(
        CalleVial{a, b, km, opciones.geometria, opciones.dobleSentido, opciones.velMaxKmH});
}

void GrafoVial::definirEscalaCuadricula(double kmX, double kmY) {
    if (!std::isfinite(kmX) || !std::isfinite(kmY) || kmX <= 0.0 || kmY <= 0.0) {
        throw std::invalid_argument("La escala de la cuadrícula debe ser finita y positiva.");
    }
    kmPorUnidadX = kmX;
    kmPorUnidadY = kmY;
}

void GrafoVial::definirZona(double norte, double sur, double oeste, double este) {
    if (!latLngValidos(norte, oeste) || !latLngValidos(sur, este)) {
        throw std::invalid_argument("La zona del mapa tiene coordenadas inválidas.");
    }
    if (!(norte > sur) || !(este > oeste)) {
        throw std::invalid_argument("La zona del mapa debe tener norte > sur y este > oeste.");
    }
    zonaNorte = norte;
    zonaSur = sur;
    zonaOeste = oeste;
    zonaEste = este;
    zonaDefinida = true;
}

bool GrafoVial::tieneZona() const { return zonaDefinida; }

PuntoRuta GrafoVial::puntoGeografico(const coordenadas &ubicacion) const {
    if (!zonaDefinida) {
        throw std::logic_error("El grafo no tiene zona geográfica definida.");
    }
    return PuntoRuta{zonaNorte - (ubicacion.getY() / 1000.0) * (zonaNorte - zonaSur),
                     zonaOeste + (ubicacion.getX() / 1000.0) * (zonaEste - zonaOeste)};
}

coordenadas GrafoVial::aCuadricula(double lat, double lng) const {
    if (!zonaDefinida) {
        throw std::logic_error("El grafo no tiene zona geográfica definida.");
    }
    const double x = (lng - zonaOeste) / (zonaEste - zonaOeste) * 1000.0;
    const double y = (zonaNorte - lat) / (zonaNorte - zonaSur) * 1000.0;
    const long xi = std::lround(std::max(0.0, std::min(1000.0, x)));
    const long yi = std::lround(std::max(0.0, std::min(1000.0, y)));
    return coordenadas(static_cast<int>(xi), static_cast<int>(yi));
}

bool GrafoVial::vacio() const { return nodos.empty(); }

int GrafoVial::cantidadNodos() const { return static_cast<int>(nodos.size()); }

int GrafoVial::cantidadAristas() const { return static_cast<int>(calles.size()); }

const NodoVial &GrafoVial::obtenerNodo(int id) const {
    validarNodo(id);
    return nodos[id];
}

const std::vector<AristaVial> &GrafoVial::vecinos(int id) const {
    validarNodo(id);
    return adyacencia[id];
}

const std::vector<CalleVial> &GrafoVial::todasLasCalles() const { return calles; }

int GrafoVial::nodoMasCercano(const coordenadas &ubicacion) const {
    int mejor = -1;
    double mejorDistancia = INFINITO;
    for (const NodoVial &nodo : nodos) {
        // Cada eje se pasa a km para medir distancia real aunque la zona no sea cuadrada.
        const double dx = (nodo.x - ubicacion.getX()) * kmPorUnidadX;
        const double dy = (nodo.y - ubicacion.getY()) * kmPorUnidadY;
        const double distancia = dx * dx + dy * dy; // sin raíz: solo se compara
        if (distancia < mejorDistancia) {
            mejorDistancia = distancia;
            mejor = nodo.id;
        }
    }
    return mejor;
}

int GrafoVial::nodoMasCercano(const coordenadas &ubicacion, double radioMaxKm) const {
    if (!std::isfinite(radioMaxKm) || radioMaxKm <= 0.0) {
        throw std::invalid_argument("El radio de enganche debe ser finito y positivo.");
    }
    const PuntoRuta punto = puntoGeografico(ubicacion);
    int mejor = -1;
    double mejorDistancia = INFINITO;
    for (const NodoVial &nodo : nodos) {
        const double distancia = distanciaHaversineKm(punto.lat, punto.lng, nodo.lat, nodo.lng);
        if (distancia < mejorDistancia) {
            mejorDistancia = distancia;
            mejor = nodo.id;
        }
    }
    if (mejor < 0 || mejorDistancia > radioMaxKm) {
        return -1;
    }
    return mejor;
}

ResultadoDijkstra GrafoVial::dijkstra(int origen, const FuncionCosto &costo) const {
    validarNodo(origen);
    if (!costo) {
        throw std::invalid_argument("Falta la función de costo.");
    }

    ResultadoDijkstra resultado;
    resultado.origen = origen;
    resultado.costo.assign(nodos.size(), INFINITO);
    resultado.previo.assign(nodos.size(), -1);
    resultado.aristaPrevia.assign(nodos.size(), -1);

    // Cola de prioridad con el nodo de menor costo acumulado al frente.
    using Par = std::pair<double, int>; // (costo acumulado, nodo)
    std::priority_queue<Par, std::vector<Par>, std::greater<Par>> pendientes;

    resultado.costo[origen] = 0.0;
    pendientes.push({0.0, origen});

    while (!pendientes.empty()) {
        const auto [acumulado, actual] = pendientes.top();
        pendientes.pop();

        // Entrada desactualizada: ya se encontró un camino mejor a este nodo.
        if (acumulado > resultado.costo[actual]) continue;

        const std::vector<AristaVial> &tramos = adyacencia[actual];
        for (std::size_t i = 0; i < tramos.size(); ++i) {
            const double paso = costo(tramos[i]);
            if (!std::isfinite(paso) || paso < 0.0) {
                throw std::invalid_argument(
                    "La función de costo devolvió un valor negativo o no finito.");
            }
            const double candidata = acumulado + paso;
            const int destino = tramos[i].destino;
            if (candidata < resultado.costo[destino]) {
                resultado.costo[destino] = candidata;
                resultado.previo[destino] = actual;
                resultado.aristaPrevia[destino] = static_cast<int>(i);
                pendientes.push({candidata, destino});
            }
        }
    }
    return resultado;
}

Ruta GrafoVial::construirRuta(const ResultadoDijkstra &resultado, int hasta) const {
    validarNodo(hasta);

    // Precondición: el resultado debe venir de este mismo grafo (y de su estado actual).
    const std::size_t n = nodos.size();
    if (resultado.costo.size() != n || resultado.previo.size() != n ||
        resultado.aristaPrevia.size() != n || resultado.origen < 0 ||
        resultado.origen >= static_cast<int>(n)) {
        throw std::invalid_argument("El resultado de Dijkstra no corresponde a este grafo.");
    }

    Ruta ruta;
    if (!resultado.alcanzable(hasta)) {
        return ruta;
    }

    // Se recorre hacia atrás desde el destino. Un camino sin repeticiones tiene a lo
    // sumo n nodos: si se pasa de ahí, el resultado tiene un ciclo.
    struct Paso {
        int desde;   // nodo anterior
        int indice;  // posición del tramo dentro de adyacencia[desde]
    };
    std::vector<int> camino;
    std::vector<Paso> pasos;
    int nodo = hasta;
    for (std::size_t contador = 0;; ++contador) {
        if (contador >= n) {
            throw std::invalid_argument("El resultado de Dijkstra contiene un ciclo.");
        }
        camino.push_back(nodo);
        if (nodo == resultado.origen) break;

        const int anterior = resultado.previo[nodo];
        const int indice = resultado.aristaPrevia[nodo];
        if (anterior < 0 || anterior >= static_cast<int>(n) || indice < 0 ||
            indice >= static_cast<int>(adyacencia[anterior].size()) ||
            adyacencia[anterior][indice].destino != nodo) {
            throw std::invalid_argument("El resultado de Dijkstra es inconsistente con el grafo.");
        }
        pasos.push_back(Paso{anterior, indice});
        nodo = anterior;
    }
    std::reverse(camino.begin(), camino.end());
    std::reverse(pasos.begin(), pasos.end());

    ruta.nodos = camino;
    ruta.puntos.push_back(PuntoRuta{nodos[camino.front()].lat, nodos[camino.front()].lng});
    double km = 0.0;
    for (std::size_t i = 0; i < pasos.size(); ++i) {
        const AristaVial &tramo = adyacencia[pasos[i].desde][pasos[i].indice];
        km += tramo.km;
        ruta.puntos.insert(ruta.puntos.end(), tramo.geometria.begin(), tramo.geometria.end());
        const int destino = camino[i + 1];
        ruta.puntos.push_back(PuntoRuta{nodos[destino].lat, nodos[destino].lng});
    }
    ruta.distanciaKm = km;
    return ruta;
}
