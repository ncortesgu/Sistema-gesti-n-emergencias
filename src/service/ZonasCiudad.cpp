#include "../../include/service/ZonasCiudad.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

using json = nlohmann::json;

namespace {

double leerNumero(const json &objeto, const char *clave, const std::string &contexto) {
    if (!objeto.is_object() || !objeto.contains(clave) ||
        !(objeto[clave].is_number_integer() || objeto[clave].is_number_unsigned() ||
          objeto[clave].is_number_float())) {
        throw std::invalid_argument(contexto + ": falta el número '" + clave + "'.");
    }
    return objeto[clave].get<double>();
}

} // namespace

void ZonasCiudad::cargar(const json &mapa) {
    lista.clear();
    bboxListo_ = false;
    if (!mapa.is_object()) {
        throw std::invalid_argument("El mapa no es un objeto JSON.");
    }
    nombreCiudad = mapa.value("nombre", std::string("Ciudad"));

    if (!mapa.contains("bbox") || !mapa["bbox"].is_object()) {
        throw std::invalid_argument("El mapa no define 'bbox'.");
    }
    const json &bbox = mapa["bbox"];
    norte_ = leerNumero(bbox, "norte", "bbox");
    sur_ = leerNumero(bbox, "sur", "bbox");
    oeste_ = leerNumero(bbox, "oeste", "bbox");
    este_ = leerNumero(bbox, "este", "bbox");
    if (!(norte_ > sur_) || !(este_ > oeste_)) {
        throw std::invalid_argument("El bbox debe cumplir norte > sur y este > oeste.");
    }
    bboxListo_ = true;

    if (!mapa.contains("zonas") || !mapa["zonas"].is_array()) {
        throw std::invalid_argument("El mapa no define la lista 'zonas'.");
    }
    for (const json &item : mapa["zonas"]) {
        if (!item.is_object() || !item.contains("id") || !item["id"].is_string()) {
            throw std::invalid_argument("Cada zona necesita un 'id' de texto.");
        }
        ZonaCiudad zona;
        zona.id = item["id"].get<std::string>();
        zona.nombre = item.value("nombre", zona.id);
        zona.peso = std::max(1.0, item.value("peso", 100000.0));
        if (item.contains("centro") && item["centro"].is_object()) {
            zona.centroLat = item["centro"].value("lat", 0.0);
            zona.centroLng = item["centro"].value("lng", 0.0);
        }
        if (item.contains("departamentos") && item["departamentos"].is_array()) {
            for (const json &depto : item["departamentos"]) {
                if (depto.is_string()) {
                    zona.departamentos.push_back(depto.get<std::string>());
                }
            }
        }
        if (!item.contains("poligono") || !item["poligono"].is_array()) {
            throw std::invalid_argument("La zona '" + zona.id + "' no tiene 'poligono'.");
        }
        for (const json &punto : item["poligono"]) {
            if (!punto.is_array() || punto.size() != 2 ||
                !(punto[0].is_number_float() || punto[0].is_number_integer()) ||
                !(punto[1].is_number_float() || punto[1].is_number_integer())) {
                throw std::invalid_argument("La zona '" + zona.id +
                                            "' tiene un punto que no es [lat, lng].");
            }
            zona.poligono.emplace_back(punto[0].get<double>(), punto[1].get<double>());
        }
        if (!zona.valida()) {
            throw std::invalid_argument("La zona '" + zona.id + "' no tiene un polígono válido.");
        }
        lista.push_back(std::move(zona));
    }
    if (lista.empty()) {
        throw std::invalid_argument("El mapa no tiene zonas cargadas.");
    }
}

const ZonaCiudad *ZonasCiudad::porId(const std::string &id) const {
    for (const ZonaCiudad &zona : lista) {
        if (zona.id == id) {
            return &zona;
        }
    }
    return nullptr;
}

const ZonaCiudad *ZonasCiudad::porPunto(double lat, double lng) const {
    for (const ZonaCiudad &zona : lista) {
        if (zona.contiene(lat, lng)) {
            return &zona;
        }
    }
    // Fuera de los polígonos (por ejemplo, un punto en el borde): se usa la zona
    // con el centro más cercano para no dejar la emergencia sin localidad.
    const ZonaCiudad *mejor = nullptr;
    double mejorDistancia = std::numeric_limits<double>::infinity();
    for (const ZonaCiudad &zona : lista) {
        const double distancia = zona.distanciaCentroKm(lat, lng);
        if (distancia < mejorDistancia) {
            mejorDistancia = distancia;
            mejor = &zona;
        }
    }
    return mejor;
}

bool ZonasCiudad::departamentoOperaEn(const std::string &departamento,
                                      const std::string &zonaId) const {
    const ZonaCiudad *zona = porId(zonaId);
    if (zona == nullptr) {
        return false;
    }
    return std::find(zona->departamentos.begin(), zona->departamentos.end(),
                     departamento) != zona->departamentos.end();
}

bool ZonasCiudad::dentroDelMapa(double lat, double lng) const {
    if (!bboxListo_) {
        return false;
    }
    return lat >= sur_ && lat <= norte_ && lng >= oeste_ && lng <= este_;
}

coordenadas ZonasCiudad::aCuadricula(double lat, double lng) const {
    if (!bboxListo_) {
        return coordenadas(0, 0);
    }
    const double x = (lng - oeste_) / (este_ - oeste_) * 1000.0;
    const double y = (norte_ - lat) / (norte_ - sur_) * 1000.0;
    const long xi = std::lround(std::max(0.0, std::min(1000.0, x)));
    const long yi = std::lround(std::max(0.0, std::min(1000.0, y)));
    return coordenadas(static_cast<int>(xi), static_cast<int>(yi));
}

std::pair<double, double> ZonasCiudad::aGeografico(const coordenadas &ubicacion) const {
    if (!bboxListo_) {
        return {0.0, 0.0};
    }
    const double lat = norte_ - (ubicacion.getY() / 1000.0) * (norte_ - sur_);
    const double lng = oeste_ + (ubicacion.getX() / 1000.0) * (este_ - oeste_);
    return {lat, lng};
}

std::pair<double, double> ZonasCiudad::puntoAleatorioEnZona(const ZonaCiudad &zona,
                                                            std::mt19937_64 &generador) const {
    double minimoLat = 90.0, maximoLat = -90.0, minimoLng = 180.0, maximoLng = -180.0;
    for (const auto &punto : zona.poligono) {
        minimoLat = std::min(minimoLat, punto.first);
        maximoLat = std::max(maximoLat, punto.first);
        minimoLng = std::min(minimoLng, punto.second);
        maximoLng = std::max(maximoLng, punto.second);
    }
    std::uniform_real_distribution<double> latDist(minimoLat, maximoLat);
    std::uniform_real_distribution<double> lngDist(minimoLng, maximoLng);
    for (int intento = 0; intento < 4000; ++intento) {
        const double lat = latDist(generador);
        const double lng = lngDist(generador);
        if (zona.contiene(lat, lng)) {
            return {lat, lng};
        }
    }
    return {zona.centroLat, zona.centroLng};
}

const ZonaCiudad *ZonasCiudad::zonaPonderada(std::mt19937_64 &generador,
                                            const std::string &departamento) const {
    std::vector<const ZonaCiudad *> candidatas;
    double total = 0.0;
    for (const ZonaCiudad &zona : lista) {
        if (!departamento.empty() &&
            std::find(zona.departamentos.begin(), zona.departamentos.end(), departamento) ==
                zona.departamentos.end()) {
            continue;
        }
        candidatas.push_back(&zona);
        total += zona.peso;
    }
    if (candidatas.empty()) {
        return nullptr;
    }
    std::uniform_real_distribution<double> distribucion(0.0, total);
    double acumulado = distribucion(generador);
    for (const ZonaCiudad *zona : candidatas) {
        acumulado -= zona->peso;
        if (acumulado <= 0.0) {
            return zona;
        }
    }
    return candidatas.back();
}

json ZonasCiudad::aJson() const {
    json zonas = json::array();
    for (const ZonaCiudad &zona : lista) {
        json poligono = json::array();
        for (const auto &punto : zona.poligono) {
            poligono.push_back({punto.first, punto.second});
        }
        zonas.push_back({
            {"id", zona.id},
            {"nombre", zona.nombre},
            {"lat", zona.centroLat},
            {"lng", zona.centroLng},
            {"peso", zona.peso},
            {"departamentos", zona.departamentos},
            {"poligono", poligono},
        });
    }
    return {
        {"ciudad", nombreCiudad},
        {"bbox", {{"norte", norte_}, {"sur", sur_}, {"oeste", oeste_}, {"este", este_}}},
        {"zonas", zonas},
    };
}
