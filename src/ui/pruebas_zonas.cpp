// Pruebas del mapa real de Bogotá: zonas, conversión de coordenadas y
// simulación de emergencias. No necesitan PostgreSQL ni red.

#include <cmath>
#include <fstream>
#include <iostream>
#include <string>

#include <nlohmann/json.hpp>

#include "../../include/service/GrafoVial.h"
#include "../../include/service/ServicioOperaciones.h"
#include "../../include/service/ZonasCiudad.h"

using json = nlohmann::json;

namespace {
int fallos = 0;

void comprobar(bool condicion, const std::string &mensaje) {
    if (!condicion) {
        ++fallos;
        std::cerr << "  FALLA: " << mensaje << "\n";
    }
}
} // namespace

int main() {
    std::ifstream archivo("config/mapa.json");
    if (!archivo) {
        std::cerr << "No se encontró config/mapa.json\n";
        return 1;
    }
    json mapa;
    archivo >> mapa;

    std::cout << "Carga de zonas\n";
    ZonasCiudad zonas;
    zonas.cargar(mapa);
    comprobar(zonas.todas().size() >= 15, "el mapa debe tener al menos 15 localidades");
    comprobar(zonas.tieneBbox(), "el mapa debe definir bbox");

    std::cout << "Pertenencia geográfica\n";
    comprobar(zonas.porPunto(4.70, -74.03) != nullptr, "Usaquén debe estar dentro del mapa");
    comprobar(zonas.porPunto(4.63, -74.15) != nullptr, "Kennedy debe estar dentro del mapa");
    comprobar(!zonas.dentroDelMapa(-33.4, -70.6), "Santiago no pertenece a Bogotá");

    const ZonaCiudad *kennedy = zonas.porId("kennedy");
    comprobar(kennedy != nullptr, "debe existir la zona kennedy");
    if (kennedy != nullptr) {
        comprobar(kennedy->contiene(4.63, -74.15) || kennedy->distanciaCentroKm(4.63, -74.15) < 3.0,
                  "Kennedy debe reconocer un punto de su zona");
        comprobar(!kennedy->contiene(4.75, -74.03), "Usaquén no puede caer en Kennedy");
    }

    std::cout << "Conversión cuadrícula <-> lat/lng\n";
    const auto [lat, lng] = zonas.aGeografico(zonas.aCuadricula(4.65, -74.08));
    comprobar(std::fabs(lat - 4.65) < 0.01, "la latitud debe conservarse con tolerancia");
    comprobar(std::fabs(lng + 74.08) < 0.01, "la longitud debe conservarse con tolerancia");

    std::cout << "Simulación de emergencias\n";
    ServicioOperaciones servicio;
    comprobar(servicio.cargarMapa("config/mapa.json"), "el servicio debe cargar el mapa");
    comprobar(servicio.cargarMapa("config/mapa.json"), "recargar el mapa no debe fallar");
    const json generadas = servicio.generarEmergencias(12);
    comprobar(generadas["generadas"].get<int>() == 12, "deben generarse 12 emergencias");
    for (const json &item : generadas["emergencias"]) {
        comprobar(item.contains("id") && item["id"].is_string(), "cada emergencia debe tener id");
        comprobar(item.contains("lat") && item.contains("lng"), "cada emergencia debe tener lat/lng");
        comprobar(item["lat"].get<double>() >= 4.4 && item["lat"].get<double>() <= 4.9,
                  "la latitud debe caer en Bogotá");
        comprobar(item["lng"].get<double>() >= -74.3 && item["lng"].get<double>() <= -73.9,
                  "la longitud debe caer en Bogotá");
        comprobar(item["severidad"].get<int>() >= 1 && item["severidad"].get<int>() <= 5,
                  "la severidad debe estar entre 1 y 5");
        comprobar(item["departamentos"].is_array() && !item["departamentos"].empty(),
                  "cada emergencia debe tener departamento");
        comprobar(item["zona"].is_string(), "cada emergencia debe quedar en una localidad");
        comprobar(item["simulada"].get<bool>(), "el origen debe marcarse como simulación");
    }

    const json flota = servicio.regenerarFlota(2, false);
    comprobar(flota["unidades"].size() == 8, "la flota debe tener 2 unidades por departamento");
    for (const json &unidad : flota["unidades"]) {
        comprobar(unidad.contains("lat") && unidad.contains("lng"),
                  "cada unidad debe tener lat/lng");
        comprobar(unidad.contains("zona") && !unidad["zona"].is_null(),
                  "cada unidad debe quedar en una zona");
    }

    if (fallos == 0) {
        std::cout << "OK: zonas, mapa y simulación funcionan.\n";
        return 0;
    }
    std::cerr << fallos << " comprobación(es) fallaron.\n";
    return 1;
}
