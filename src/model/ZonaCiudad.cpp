#include "../../include/model/ZonaCiudad.h"

#include <algorithm>
#include <cmath>

bool ZonaCiudad::contiene(double lat, double lng) const {
    if (!valida()) {
        return false;
    }
    bool dentro = false;
    const std::size_t n = poligono.size();
    for (std::size_t i = 0, j = n - 1; i < n; j = i++) {
        const double latI = poligono[i].first;
        const double lngI = poligono[i].second;
        const double latJ = poligono[j].first;
        const double lngJ = poligono[j].second;
        if ((latI > lat) != (latJ > lat)) {
            const double corte = (lngJ - lngI) * (lat - latI) / (latJ - latI) + lngI;
            if (lng < corte) {
                dentro = !dentro;
            }
        }
    }
    return dentro;
}

double ZonaCiudad::distanciaCentroKm(double lat, double lng) const {
    constexpr double PI = 3.14159265358979323846;
    constexpr double RADIO = 6371.0088;
    const double dLat = (lat - centroLat) * PI / 180.0;
    const double dLng = (lng - centroLng) * PI / 180.0;
    const double a = std::sin(dLat / 2) * std::sin(dLat / 2) +
                     std::cos(centroLat * PI / 180.0) * std::cos(lat * PI / 180.0) *
                         std::sin(dLng / 2) * std::sin(dLng / 2);
    const double acotado = std::min(1.0, std::max(0.0, a));
    return 2.0 * RADIO * std::asin(std::sqrt(acotado));
}
