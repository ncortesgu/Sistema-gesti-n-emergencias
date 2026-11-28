// Pruebas automáticas del grafo vial y de la asignación por calles.
// Termina con código 0 si todo pasa y con 1 si algo falla.
//
// Zona de prueba (cuadrícula 0-1000 sobre lat/lng reales, cerca de Bogotá):
//   norte 4.640, sur 4.630, oeste -74.090, este -74.070
// Una unidad de x vale ~2.2 m y una de y ~1.1 m: la cuadrícula NO es isótropa, y por eso
// el radio de enganche se mide con Haversine y no con x,y.

#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

#include "model/usuario.h"
#include "service/GestorRecursos.h"
#include "service/GrafoVial.h"

namespace {

int fallos = 0;

void comprobar(bool condicion, const std::string &descripcion) {
    if (!condicion) {
        ++fallos;
        std::cout << "  FALLA: " << descripcion << "\n";
    }
}

bool casi(double a, double b, double tolerancia = 1e-6) { return std::fabs(a - b) <= tolerancia; }

template <typename F>
bool lanza(F &&f) {
    try {
        f();
    } catch (const std::exception &) {
        return true;
    }
    return false;
}

constexpr double NORTE = 4.640, SUR = 4.630, OESTE = -74.090, ESTE = -74.070;

int gx(double lng) { return static_cast<int>(std::lround((lng - OESTE) / (ESTE - OESTE) * 1000.0)); }
int gy(double lat) { return static_cast<int>(std::lround((NORTE - lat) / (NORTE - SUR) * 1000.0)); }

int nodo(GrafoVial &g, const std::string &nombre, double lat, double lng) {
    return g.agregarNodo(nombre, lat, lng, gx(lng), gy(lat));
}

coordenadas celda(double lat, double lng) { return coordenadas(gx(lng), gy(lat)); }

bool mismoPunto(const PuntoRuta &p, double lat, double lng) {
    return casi(p.lat, lat, 1e-9) && casi(p.lng, lng, 1e-9);
}

// ---- 1. Geometría: orden de los puntos en ambos sentidos ----
void pruebaGeometriaYSentido() {
    std::cout << "Geometria en ambos sentidos\n";
    GrafoVial g;
    g.definirZona(NORTE, SUR, OESTE, ESTE);
    const int a = nodo(g, "A", 4.636, -74.086);
    const int b = nodo(g, "B", 4.636, -74.082);
    OpcionesCalle calle;
    calle.geometria = {{4.6365, -74.085}, {4.6365, -74.083}}; // g1, g2: curva hacia el norte
    g.agregarArista(a, b, calle);

    const Ruta ida = g.construirRuta(g.dijkstra(a), b);
    comprobar(ida.valida() && ida.puntos.size() == 4, "ida A->B tiene 4 puntos (A, g1, g2, B)");
    if (ida.puntos.size() == 4) {
        comprobar(mismoPunto(ida.puntos[0], 4.636, -74.086), "ida: primer punto = A");
        comprobar(mismoPunto(ida.puntos[1], 4.6365, -74.085), "ida: segundo punto = g1");
        comprobar(mismoPunto(ida.puntos[2], 4.6365, -74.083), "ida: tercer punto = g2");
        comprobar(mismoPunto(ida.puntos[3], 4.636, -74.082), "ida: ultimo punto = B");
    }

    const Ruta vuelta = g.construirRuta(g.dijkstra(b), a);
    comprobar(vuelta.puntos.size() == 4, "vuelta B->A tiene 4 puntos");
    if (vuelta.puntos.size() == 4) {
        comprobar(mismoPunto(vuelta.puntos[0], 4.636, -74.082), "vuelta: primer punto = B");
        comprobar(mismoPunto(vuelta.puntos[1], 4.6365, -74.083), "vuelta: segundo punto = g2 (invertida)");
        comprobar(mismoPunto(vuelta.puntos[2], 4.6365, -74.085), "vuelta: tercer punto = g1 (invertida)");
        comprobar(mismoPunto(vuelta.puntos[3], 4.636, -74.086), "vuelta: ultimo punto = A");
    }
    comprobar(casi(ida.distanciaKm, vuelta.distanciaKm), "la longitud es la misma en ambos sentidos");
    // La longitud sale del trazado completo, no de la recta A-B.
    const double recta = GrafoVial::distanciaHaversineKm(4.636, -74.086, 4.636, -74.082);
    comprobar(ida.distanciaKm > recta, "con curva, la calle es mas larga que la recta entre nodos");
}

// ---- 2. Sentido único ----
void pruebaSentidoUnico() {
    std::cout << "Calle de sentido unico\n";
    GrafoVial g;
    g.definirZona(NORTE, SUR, OESTE, ESTE);
    const int a = nodo(g, "A", 4.636, -74.086);
    const int b = nodo(g, "B", 4.636, -74.082);
    OpcionesCalle calle;
    calle.dobleSentido = false;
    g.agregarArista(a, b, calle);
    comprobar(g.cantidadAristas() == 1, "una calle");
    comprobar(g.construirRuta(g.dijkstra(a), b).valida(), "A->B se puede recorrer");
    comprobar(!g.construirRuta(g.dijkstra(b), a).valida(), "B->A esta prohibido (sin ruta)");
}

// ---- 3. Calles paralelas y distancia vs tiempo ----
void pruebaParalelasYTiempo() {
    std::cout << "Calles paralelas, distancia y tiempo\n";
    GrafoVial g;
    g.definirZona(NORTE, SUR, OESTE, ESTE);
    const int a = nodo(g, "A", 4.636, -74.086);
    const int b = nodo(g, "B", 4.636, -74.082);

    OpcionesCalle larga; // 1.0 km, sin limite
    larga.km = 1.0;
    larga.geometria = {{4.6370, -74.084}}; // punto p1
    OpcionesCalle corta; // 0.5 km pero con limite de 5 km/h
    corta.km = 0.5;
    corta.velMaxKmH = 5.0;
    corta.geometria = {{4.6350, -74.084}}; // punto q1
    g.agregarArista(a, b, larga);
    g.agregarArista(a, b, corta);

    // Por kilometros gana la corta (0.5 km): se usa SU geometria.
    const ResultadoDijkstra porKm = g.dijkstra(a, GrafoVial::costoKm);
    const Ruta rutaKm = g.construirRuta(porKm, b);
    comprobar(rutaKm.puntos.size() == 3 && mismoPunto(rutaKm.puntos[1], 4.6350, -74.084),
              "por km se elige la calle corta con su geometria (q1)");
    comprobar(casi(rutaKm.distanciaKm, 0.5), "distancia por km = 0.5");

    // Por tiempo a 30 km/h: larga = 2.0 min; corta = 60*0.5/5 = 6.0 min -> gana la larga.
    const ResultadoDijkstra porTiempo = g.dijkstra(a, GrafoVial::costoTiempoMin(30.0));
    const Ruta rutaT = g.construirRuta(porTiempo, b);
    comprobar(rutaT.puntos.size() == 3 && mismoPunto(rutaT.puntos[1], 4.6370, -74.084),
              "por tiempo se elige la calle larga con su geometria (p1), no la paralela");
    comprobar(casi(porTiempo.costo[b], 2.0), "el costo optimizado es tiempo: 2.0 min");
    comprobar(casi(rutaT.distanciaKm, 1.0), "la distancia real de la ruta elegida se conserva: 1.0 km");

    // La vuelta (calle de doble sentido) usa la geometria de la elegida, invertida.
    const Ruta vuelta = g.construirRuta(g.dijkstra(b, GrafoVial::costoTiempoMin(30.0)), a);
    comprobar(vuelta.puntos.size() == 3 && mismoPunto(vuelta.puntos[1], 4.6370, -74.084),
              "la vuelta tambien usa la calle larga");
}

// ---- 4. Validación de velocidades y de calles ----
void pruebaValidaciones() {
    std::cout << "Validacion de velocidades\n";
    const double inf = std::numeric_limits<double>::infinity();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    comprobar(lanza([] { GrafoVial::costoTiempoMin(0.0); }), "velocidad 0 rechazada");
    comprobar(lanza([] { GrafoVial::costoTiempoMin(-10.0); }), "velocidad negativa rechazada");
    comprobar(lanza([&] { GrafoVial::costoTiempoMin(nan); }), "velocidad NaN rechazada");
    comprobar(lanza([&] { GrafoVial::costoTiempoMin(inf); }), "velocidad infinita rechazada");

    GrafoVial g;
    const int a = nodo(g, "A", 4.636, -74.086);
    const int b = nodo(g, "B", 4.636, -74.082);
    for (double invalido : {-1.0, nan, inf}) {
        OpcionesCalle calle;
        calle.velMaxKmH = invalido;
        comprobar(lanza([&] { g.agregarArista(a, b, calle); }), "limite de calle invalido rechazado");
    }
    comprobar(g.cantidadAristas() == 0, "las calles rechazadas no dejan nada a medias");

    GestorRecursos gestor;
    for (double invalido : {0.0, -5.0, nan, inf}) {
        comprobar(lanza([&] { gestor.registrarUnidad("ambulancia", "X", 1.0, invalido); }),
                  "unidad con velocidad invalida rechazada al registrarla");
    }
    comprobar(gestor.unidadesDisponibles("ambulancia") == 0, "no quedo registrada ninguna unidad invalida");
}

// ---- 5. Enganche a la red: Haversine, no x,y ----
void pruebaEnganche() {
    std::cout << "Enganche a nodos (radio 150 m, Haversine)\n";
    GrafoVial g;
    comprobar(lanza([&] { g.nodoMasCercano(coordenadas(500, 500), 0.15); }),
              "sin zona definida no se puede enganchar (logic_error)");
    comprobar(lanza([&] { g.definirZona(NORTE, SUR, ESTE, OESTE); }), "zona invertida rechazada");
    g.definirZona(NORTE, SUR, OESTE, ESTE);
    const int centro = nodo(g, "centro", 4.635, -74.080); // cuadricula (500, 500)
    comprobar(g.nodoMasCercano(coordenadas(500, 500), RADIO_ENGANCHE_KM) == centro, "sobre el nodo: se engancha");
    comprobar(RADIO_ENGANCHE_KM == 0.150, "el radio es de 150 m");
    comprobar(lanza([&] { g.nodoMasCercano(coordenadas(500, 500), 0.0); }), "radio 0 rechazado");

    // 1 unidad de x = ~2.2 m, 1 unidad de y = ~1.1 m. Mismo numero de unidades, distinta distancia real.
    comprobar(g.nodoMasCercano(coordenadas(566, 500), RADIO_ENGANCHE_KM) == centro,
              "66 unidades en x (~146 m) entran");
    comprobar(g.nodoMasCercano(coordenadas(570, 500), RADIO_ENGANCHE_KM) == -1,
              "70 unidades en x (~155 m) quedan fuera");
    comprobar(g.nodoMasCercano(coordenadas(500, 130 + 500), RADIO_ENGANCHE_KM) == centro,
              "130 unidades en y (~145 m) entran");
    comprobar(g.nodoMasCercano(coordenadas(500, 640), RADIO_ENGANCHE_KM) == -1,
              "140 unidades en y (~155 m) quedan fuera");

    // La distancia usada es exactamente la de Haversine entre el punto convertido y el nodo.
    const PuntoRuta p = g.puntoGeografico(coordenadas(570, 500));
    const double d = GrafoVial::distanciaHaversineKm(p.lat, p.lng, 4.635, -74.080);
    comprobar(d > 0.150 && d < 0.160, "distancia Haversine del punto (570,500) ~ 155 m");
    comprobar(g.nodoMasCercano(coordenadas(570, 500), d + 1e-6) == centro, "con radio algo mayor, entra");
}

// ---- 6. Asignación por calles ----
Usuario emergencia(const coordenadas &ubicacion) {
    Usuario u(ubicacion, "3000000000", 1, "ambulancia");
    u.setId("EMG-TEST");
    return u;
}

void pruebaAsignacion() {
    std::cout << "Asignacion por calles (sin euclidiana)\n";
    // Fila A - B - C y un nodo E bajo B. D es una isla sin calles.
    GrafoVial g;
    g.definirZona(NORTE, SUR, OESTE, ESTE);
    const int a = nodo(g, "A", 4.636, -74.086);
    const int b = nodo(g, "B", 4.636, -74.082);
    const int c = nodo(g, "C", 4.636, -74.078);
    const int e = nodo(g, "E", 4.634, -74.082);
    nodo(g, "D", 4.633, -74.080); // isla
    g.agregarArista(a, b);
    g.agregarArista(b, c);
    g.agregarArista(b, e);

    GestorRecursos gestor;
    Usuario sinMapa = emergencia(celda(4.636, -74.078));
    std::string id;
    Ruta ruta;
    double eta = -1.0;
    comprobar(lanza([&] { gestor.asignarUnidadVial(sinMapa, id, ruta, eta); }),
              "sin mapa: error de configuracion (no hay respaldo euclidiano)");
    gestor.setMapa(&g);

    // U_ISLA es la mas cercana en linea recta pero esta desconectada; U_E es la mas cercana por
    // recta entre las conectadas; U_A esta mas lejos pero es mas rapida y gana por tiempo.
    gestor.registrarUnidad("ambulancia", "U_ISLA", 1.0, 90.0, celda(4.633, -74.080));
    gestor.registrarUnidad("ambulancia", "U_E", 1.0, 30.0, celda(4.634, -74.082));
    gestor.registrarUnidad("ambulancia", "U_A", 1.0, 45.0, celda(4.636, -74.086));
    gestor.registrarUnidad("ambulancia", "U_LEJOS", 1.0, 90.0, celda(4.6395, -74.0895)); // fuera de la red

    Usuario u = emergencia(celda(4.636, -74.078)); // sobre C
    const ResultadoAsignacion r = gestor.asignarUnidadVial(u, id, ruta, eta);
    comprobar(r == ResultadoAsignacion::Asignada, "hay unidad con ruta valida");
    comprobar(id == "U_A", "gana U_A por tiempo de viaje (no la mas cercana en linea recta, ni la isla)");
    const double kmEsperado =
        2.0 * GrafoVial::distanciaHaversineKm(4.636, -74.086, 4.636, -74.082);
    comprobar(casi(ruta.distanciaKm, kmEsperado, 0.01), "ruta: km reales A->B->C");
    comprobar(casi(eta, 60.0 * ruta.distanciaKm / 45.0, 1e-9), "eta_min = 60 * km / velocidad");
    comprobar(ruta.nodos.size() == 3 && ruta.nodos.front() == a && ruta.nodos.back() == c,
              "ruta A -> B -> C");
    comprobar(!ruta.puntos.empty() && mismoPunto(ruta.puntos.front(), 4.636, -74.086) &&
                  mismoPunto(ruta.puntos.back(), 4.636, -74.078),
              "la ruta empieza en la unidad y termina en la emergencia");
    comprobar(gestor.unidadesDisponibles("ambulancia") == 3, "la unidad asignada queda ocupada");

    // Siguiente emergencia: ahora U_E es la mejor entre las que tienen ruta (U_ISLA y U_LEJOS no).
    Usuario u2 = emergencia(celda(4.636, -74.078));
    comprobar(gestor.asignarUnidadVial(u2, id, ruta, eta) == ResultadoAsignacion::Asignada && id == "U_E",
              "segunda emergencia: U_E (U_ISLA y U_LEJOS siguen excluidas)");

    // Quedan U_ISLA y U_LEJOS: ninguna tiene ruta -> SinRutaVial (la emergencia queda pendiente).
    Usuario u3 = emergencia(celda(4.636, -74.078));
    comprobar(gestor.asignarUnidadVial(u3, id, ruta, eta) == ResultadoAsignacion::SinRutaVial,
              "solo quedan unidades sin ruta: SinRutaVial");
    comprobar(gestor.unidadesDisponibles("ambulancia") == 2, "no se asigno ninguna unidad sin ruta");

    // Emergencia lejos de toda calle: nadie tiene ruta.
    Usuario fuera = emergencia(celda(4.6395, -74.0895));
    comprobar(gestor.asignarUnidadVial(fuera, id, ruta, eta) == ResultadoAsignacion::SinRutaVial,
              "emergencia fuera de la red vial (>150 m): SinRutaVial");

    // Departamento sin unidades libres.
    Usuario otro(celda(4.636, -74.078), "3000000000", 1, "bomberos");
    comprobar(gestor.asignarUnidadVial(otro, id, ruta, eta) == ResultadoAsignacion::SinUnidadesLibres,
              "departamento sin unidades: SinUnidadesLibres");
}

// ---- 7. Calle de sentido único en la asignación ----
void pruebaAsignacionSentidoUnico() {
    std::cout << "Asignacion con calle de sentido unico\n";
    GrafoVial g;
    g.definirZona(NORTE, SUR, OESTE, ESTE);
    const int p = nodo(g, "P", 4.636, -74.086);
    const int q = nodo(g, "Q", 4.636, -74.082);
    OpcionesCalle unico;
    unico.dobleSentido = false; // solo P -> Q
    g.agregarArista(p, q, unico);

    GestorRecursos gestor;
    gestor.setMapa(&g);
    gestor.registrarUnidad("ambulancia", "EN_Q", 1.0, 40.0, celda(4.636, -74.082));
    std::string id;
    Ruta ruta;
    double eta = -1.0;
    Usuario enP = emergencia(celda(4.636, -74.086));
    comprobar(gestor.asignarUnidadVial(enP, id, ruta, eta) == ResultadoAsignacion::SinRutaVial,
              "unidad en Q no puede ir a P (calle de sentido unico P->Q)");

    GestorRecursos otro; // solo una unidad en P: si puede ir a Q siguiendo el sentido
    otro.setMapa(&g);
    otro.registrarUnidad("ambulancia", "EN_P", 1.0, 40.0, celda(4.636, -74.086));
    Usuario enQ = emergencia(celda(4.636, -74.082));
    comprobar(otro.asignarUnidadVial(enQ, id, ruta, eta) == ResultadoAsignacion::Asignada && id == "EN_P",
              "unidad en P si puede ir a Q");
    comprobar(ruta.nodos.size() == 2 && ruta.nodos.front() == p && ruta.nodos.back() == q,
              "ruta P -> Q");
}

} // namespace

int main() {
    pruebaGeometriaYSentido();
    pruebaSentidoUnico();
    pruebaParalelasYTiempo();
    pruebaValidaciones();
    pruebaEnganche();
    pruebaAsignacion();
    pruebaAsignacionSentidoUnico();

    if (fallos == 0) {
        std::cout << "\nTodas las pruebas pasaron.\n";
        return 0;
    }
    std::cout << "\n" << fallos << " comprobacion(es) fallaron.\n";
    return 1;
}
