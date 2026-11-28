// Demo por consola del grafo vial (Dijkstra). No usa el servidor ni el panel.
//
// Cuadrícula de 3x3 intersecciones de SIMULACIÓN (coordenadas aproximadas,
// no verificadas contra un mapa real). Una calle está cerrada a propósito:
// la unidad A queda geométricamente más cerca de la emergencia, pero por las
// calles llega antes la unidad B. Eso es lo que el grafo aporta frente a la
// distancia euclidiana.
//
//   N0 -- N1    N2        (la calle N1-N4 está cerrada)
//    |           |
//   N3 -- N4 -- N5        Emergencia en N4, unidad A en N1, unidad B en N6
//    |     |     |
//   N6 -- N7 -- N8

#include <cmath>
#include <functional>
#include <limits>
#include <iomanip>
#include <iostream>
#include <string>

#include "model/coordenadas.h"
#include "service/GrafoVial.h"

namespace {

// Anota la línea de una comprobación que falla.
#define VERIFICAR(cond) do { if (!(cond)) { okExtra = false; std::cout << "  fallo en la linea " << __LINE__ << ": " #cond "\n"; } } while (0)

struct UnidadDemo {
    std::string id;
    coordenadas ubicacion;
    double velocidadKmH;
};

// Tolerancia de 10 cm: la longitud de una calle horizontal varía apenas con la latitud.
bool casiIgual(double a, double b, double tolerancia = 1e-4) {
    return std::fabs(a - b) < tolerancia;
}

void imprimirRuta(const GrafoVial &grafo, const Ruta &ruta) {
    for (std::size_t i = 0; i < ruta.nodos.size(); ++i) {
        const NodoVial &nodo = grafo.obtenerNodo(ruta.nodos[i]);
        std::cout << (i == 0 ? "    " : " -> ") << nodo.nombre;
    }
    std::cout << "\n";
}

} // namespace

int main() {
    GrafoVial grafo;

    // Nodo (fila r, columna c): lat baja con la fila, lng sube con la columna.
    const double latNorte = 4.6380;
    const double lngOeste = -74.0830;
    const double paso = 0.0020; // ~220 m
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            grafo.agregarNodo("N" + std::to_string(r * 3 + c), latNorte - r * paso,
                              lngOeste + c * paso, c * 500, r * 500);
        }
    }
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            const int id = r * 3 + c;
            if (c < 2) grafo.agregarArista(id, id + 1);
            if (r < 2 && id != 1) grafo.agregarArista(id, id + 3); // id 1 = calle N1-N4 cerrada
        }
    }

    std::cout << "Grafo: " << grafo.cantidadNodos() << " nodos, "
              << grafo.cantidadAristas() << " calles.\n";

    const coordenadas emergencia(500, 500);
    const UnidadDemo unidades[] = {
        {"A", coordenadas(500, 0), 40.0},
        {"B", coordenadas(0, 1000), 30.0},
    };

    const int nodoEmergencia = grafo.nodoMasCercano(emergencia);

    std::cout << std::fixed << std::setprecision(3);
    std::string mejorId;
    double mejorTiempo = 0.0;
    double mejorTiempoEuclidiano = 0.0;
    std::string mejorIdEuclidiano;
    Ruta rutaA, rutaB;

    for (const UnidadDemo &unidad : unidades) {
        // Dijkstra desde la unidad hacia la emergencia, con el costo en minutos de ESA unidad.
        const int nodoUnidad = grafo.nodoMasCercano(unidad.ubicacion);
        const ResultadoDijkstra desdeUnidad =
            grafo.dijkstra(nodoUnidad, GrafoVial::costoTiempoMin(unidad.velocidadKmH));
        const Ruta ruta = grafo.construirRuta(desdeUnidad, nodoEmergencia);
        const double minutos = desdeUnidad.costo[nodoEmergencia];
        (unidad.id == "A" ? rutaA : rutaB) = ruta;

        const double dx = unidad.ubicacion.getX() - emergencia.getX();
        const double dy = unidad.ubicacion.getY() - emergencia.getY();
        const double euclidiana = std::sqrt(dx * dx + dy * dy);

        std::cout << "\nUnidad " << unidad.id << " (" << unidad.velocidadKmH << " km/h):\n"
                  << "  distancia euclidiana en la cuadricula: " << euclidiana << "\n"
                  << "  distancia por calles: " << ruta.distanciaKm << " km, "
                  << minutos << " min\n"
                  << "  ruta (unidad -> emergencia):\n";
        imprimirRuta(grafo, ruta);

        if (mejorId.empty() || minutos < mejorTiempo) {
            mejorId = unidad.id;
            mejorTiempo = minutos;
        }
        if (mejorIdEuclidiano.empty() || euclidiana < mejorTiempoEuclidiano) {
            mejorIdEuclidiano = unidad.id;
            mejorTiempoEuclidiano = euclidiana;
        }
    }

    std::cout << "\nPor distancia euclidiana habria ganado la unidad " << mejorIdEuclidiano
              << "; por calles gana la unidad " << mejorId << ".\n";

    // Comprobaciones con valores calculados a mano:
    //   B: N6->N7 (horizontal) + N7->N4 (vertical)            ~ 0.443 km
    //   A: N1->N0 (horizontal) + N0->N3 (vertical) + N3->N4   ~ 0.664 km
    const double horizontal = GrafoVial::distanciaHaversineKm(4.6380, -74.0830, 4.6380, -74.0810);
    const double vertical = GrafoVial::distanciaHaversineKm(4.6380, -74.0830, 4.6360, -74.0830);
    bool ok = true;
    ok = ok && mejorId == "B" && mejorIdEuclidiano == "A";
    ok = ok && casiIgual(rutaB.distanciaKm, horizontal + vertical);
    ok = ok && casiIgual(rutaA.distanciaKm, 2 * horizontal + vertical);
    ok = ok && rutaB.nodos.size() == 3 && rutaA.nodos.size() == 4;

    // Nodo aislado: no debe haber ruta.
    const int aislado = grafo.agregarNodo("N9 (aislado)", 4.6300, -74.0900, 1000, 1000);
    const ResultadoDijkstra conAislado = grafo.dijkstra(nodoEmergencia);
    ok = ok && !conAislado.alcanzable(aislado) && !grafo.construirRuta(conAislado, aislado).valida();

    std::cout << (ok ? "\nVerificacion: OK\n" : "\nVerificacion: FALLO\n");

    // ---- Pruebas adicionales: sentido de calles, costo por tiempo y validaciones ----
    bool okExtra = true;
    auto lanza = [](const std::function<void()> &f) {
        try { f(); } catch (const std::exception &) { return true; }
        return false;
    };

    // 1) Sentido único: triángulo P0->P1->P2 y calle P0->P2 lenta (30 km/h) y corta.
    //    Ida P0->P2 por la calle lenta; vuelta P2->P0 solo por P1 (sentido único).
    {
        GrafoVial g;
        const int p0 = g.agregarNodo("P0", 4.6380, -74.0830, 0, 0);
        const int p1 = g.agregarNodo("P1", 4.6380, -74.0810, 500, 0);
        const int p2 = g.agregarNodo("P2", 4.6380, -74.0790, 1000, 0);
        OpcionesCalle uno; uno.dobleSentido = false;
        g.agregarArista(p0, p1, uno);
        g.agregarArista(p1, p2, uno);
        OpcionesCalle directa; directa.km = 0.5; directa.dobleSentido = false;
        g.agregarArista(p2, p0, directa); // solo P2 -> P0
        const ResultadoDijkstra ida = g.dijkstra(p0);
        const ResultadoDijkstra vuelta = g.dijkstra(p2);
        VERIFICAR(ida.alcanzable(p2) && ida.costo[p2] > 0.35 && ida.costo[p2] < 0.5);
        VERIFICAR(casiIgual(vuelta.costo[p0], 0.5));
        VERIFICAR(!g.dijkstra(p1).alcanzable(p0) == false); // P1->P2->P0 existe
        VERIFICAR(g.cantidadAristas() == 3);
        // Contra el sentido: P1 no llega a P0 directamente, pero sí por P2.
        VERIFICAR(g.construirRuta(g.dijkstra(p1), p0).nodos.size() == 3);
    }

    // 2) Costo por tiempo: dos caminos N0->N2. Corto con límite 20 km/h, largo sin límite.
    //    Una unidad de 60 km/h debe preferir el largo; con km, el corto gana siempre.
    {
        GrafoVial g;
        const int a = g.agregarNodo("A", 4.6380, -74.0830, 0, 0);
        const int b = g.agregarNodo("B", 4.6380, -74.0810, 500, 0);
        const int c = g.agregarNodo("C", 4.6380, -74.0790, 1000, 0);
        OpcionesCalle lenta; lenta.km = 1.0; lenta.velMaxKmH = 20.0;      // 3 min a 60 km/h = 3.0
        g.agregarArista(a, c, lenta);
        OpcionesCalle libre; libre.km = 0.6;                              // 0.6 km: 0.6 min
        g.agregarArista(a, b, libre);
        OpcionesCalle libre2; libre2.km = 0.6;
        g.agregarArista(b, c, libre2);                                    // total 1.2 min
        const ResultadoDijkstra porKm = g.dijkstra(a);
        const ResultadoDijkstra porTiempo = g.dijkstra(a, GrafoVial::costoTiempoMin(60.0));
        VERIFICAR(g.construirRuta(porKm, c).nodos.size() == 2);
        VERIFICAR(g.construirRuta(porTiempo, c).nodos.size() == 3);
        VERIFICAR(casiIgual(porTiempo.costo[c], 1.2, 1e-9));
        // Una unidad de 10 km/h va igual de lenta en ambas: gana la corta.
        VERIFICAR(g.construirRuta(g.dijkstra(a, GrafoVial::costoTiempoMin(10.0)), c).nodos.size() == 2);
        // Calles paralelas A-B: usa la más rápida (índice guardado).
        OpcionesCalle paralela; paralela.km = 0.2;
        g.agregarArista(a, b, paralela);
        const Ruta rp = g.construirRuta(g.dijkstra(a), b);
        VERIFICAR(casiIgual(rp.distanciaKm, 0.2, 1e-9));
    }

    // 3) Validaciones.
    {
        GrafoVial g;
        const int a = g.agregarNodo("A", 4.6380, -74.0830, 0, 0);
        const int b = g.agregarNodo("B", 4.6380, -74.0810, 500, 0);
        const double nan = std::nan("");
        const double inf = std::numeric_limits<double>::infinity();
        VERIFICAR(lanza([&] { g.agregarArista(a, b, nan); }));
        VERIFICAR(lanza([&] { g.agregarArista(a, b, inf); }));
        VERIFICAR(lanza([&] { g.agregarArista(a, a, 1.0); }));
        VERIFICAR(lanza([&] { OpcionesCalle o; o.velMaxKmH = nan; g.agregarArista(a, b, o); }));
        VERIFICAR(lanza([&] { OpcionesCalle o; o.velMaxKmH = -5; g.agregarArista(a, b, o); }));
        VERIFICAR(lanza([&] { g.agregarNodo("X", nan, 0, 0, 0); }));
        VERIFICAR(lanza([&] { g.agregarNodo("X", 95.0, 0, 0, 0); }));
        VERIFICAR(lanza([&] { g.agregarNodo("X", 0, 0, 2000, 0); }));
        VERIFICAR(g.cantidadAristas() == 0); // nada quedó a medias
        g.agregarArista(a, b, 1.0);
        VERIFICAR(lanza([&] { g.dijkstra(a, [](const AristaVial &) { return -1.0; }); }));
        VERIFICAR(lanza([&] { g.dijkstra(a, [](const AristaVial &) { return std::nan(""); }); }));
        VERIFICAR(lanza([&] { GrafoVial::costoTiempoMin(0.0); }));
        VERIFICAR(lanza([&] { GrafoVial::distanciaHaversineKm(nan, 0, 0, 0); }));
        // Haversine en puntos casi antípodas: debe ser finito (el valor intermedio se acota).
        const double antipodas = GrafoVial::distanciaHaversineKm(0.0, 0.0, 0.0, 180.0);
        VERIFICAR(std::isfinite(antipodas) && antipodas > 20000.0);
        const double antipodas2 = GrafoVial::distanciaHaversineKm(89.9999999, 0.0, -89.9999999, 180.0);
        VERIFICAR(std::isfinite(antipodas2));

        // construirRuta con un resultado ajeno o manipulado.
        ResultadoDijkstra bueno = g.dijkstra(a);
        ResultadoDijkstra corto = bueno; corto.costo.pop_back();
        VERIFICAR(lanza([&] { g.construirRuta(corto, b); }));
        // Ciclo: b y c se apuntan entre sí y nunca llegan al origen a.
        const int c = g.agregarNodo("C", 4.6380, -74.0790, 1000, 0);
        g.agregarArista(b, c, 1.0);
        ResultadoDijkstra ciclo = g.dijkstra(a);
        ciclo.previo[b] = c; ciclo.aristaPrevia[b] = 0; // adyacencia[c][0] = c -> b
        ciclo.previo[c] = b; ciclo.aristaPrevia[c] = 1; // adyacencia[b][1] = b -> c
        VERIFICAR(lanza([&] { g.construirRuta(ciclo, b); }));
        // Un resultado calculado antes de agregar el nodo c ya no corresponde al grafo.
        VERIFICAR(lanza([&] { g.construirRuta(bueno, b); }));
        ResultadoDijkstra indice = g.dijkstra(a); indice.aristaPrevia[b] = 99;
        VERIFICAR(lanza([&] { g.construirRuta(indice, b); }));
        VERIFICAR(lanza([&] { g.construirRuta(bueno, 7); }));
    }

    std::cout << (okExtra ? "Pruebas adicionales: OK\n" : "Pruebas adicionales: FALLO\n");
    return (ok && okExtra) ? 0 : 1;
}
