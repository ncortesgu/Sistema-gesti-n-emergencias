#ifndef ZONA_CIUDAD_H
#define ZONA_CIUDAD_H

#include <string>
#include <utility>
#include <vector>

/**
 * @brief Una localidad o zona operativa de la ciudad.
 *
 * El polígono se guarda en orden [lat, lng] para que sea fácil de leer en el
 * JSON del mapa. La zona conoce qué departamentos operan en ella y su peso
 * poblacional, que se usa para generar emergencias de forma realista.
 */
struct ZonaCiudad {
    std::string id;
    std::string nombre;
    std::vector<std::pair<double, double>> poligono; // (lat, lng)
    double centroLat = 0.0;
    double centroLng = 0.0;
    double peso = 1.0;
    std::vector<std::string> departamentos;

    /** Punto dentro del polígono (ray casting). */
    bool contiene(double lat, double lng) const;

    /** Distancia aproximada al centro de la zona, en km (Haversine). */
    double distanciaCentroKm(double lat, double lng) const;

    bool valida() const { return poligono.size() >= 3; }
};

#endif // ZONA_CIUDAD_H
