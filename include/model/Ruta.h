#ifndef RUTA_H
#define RUTA_H

#include <algorithm>
#include <vector>

// Punto geográfico de una ruta (para dibujarla en Leaflet).
struct PuntoRuta {
    double lat;
    double lng;
};

// Resultado de un cálculo de ruta sobre el grafo vial.
// `nodos` y `puntos` describen el mismo recorrido, en el mismo orden.
struct Ruta {
    std::vector<int> nodos;        // ids de las intersecciones por las que pasa
    std::vector<PuntoRuta> puntos; // trazado lat/lng para dibujar: incluye las
                                   // intersecciones y los puntos intermedios de
                                   // las calles con curvas (puede tener más
                                   // elementos que `nodos`)
    double distanciaKm = 0.0;

    bool valida() const { return !nodos.empty(); }

    // Da la vuelta al recorrido (por ejemplo, de "emergencia -> unidad"
    // a "unidad -> emergencia").
    void invertir() {
        std::reverse(nodos.begin(), nodos.end());
        std::reverse(puntos.begin(), puntos.end());
    }
};

#endif // RUTA_H
