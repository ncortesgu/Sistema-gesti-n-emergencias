#ifndef ZONAS_CIUDAD_H
#define ZONAS_CIUDAD_H

#include <random>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "model/ZonaCiudad.h"
#include "model/coordenadas.h"

/**
 * @brief Catálogo de zonas (localidades) de la ciudad y conversión de
 * coordenadas entre la cuadrícula interna 0-1000 y latitud/longitud.
 *
 * El mapa define un `bbox` (norte, sur, oeste, este). La cuadrícula sigue la
 * misma convención que `GrafoVial`: x crece hacia el este e y hacia el sur.
 */
class ZonasCiudad {
private:
    std::vector<ZonaCiudad> lista;
    std::string nombreCiudad;
    double norte_ = 0.0;
    double sur_ = 0.0;
    double oeste_ = 0.0;
    double este_ = 0.0;
    bool bboxListo_ = false;

public:
    ZonasCiudad() = default;

    /** Carga `bbox` y `zonas` desde el JSON del mapa. Lanza std::invalid_argument si el
     *  archivo no trae una zona válida. */
    void cargar(const nlohmann::json &mapa);

    bool vacia() const { return lista.empty(); }
    bool tieneBbox() const { return bboxListo_; }
    const std::vector<ZonaCiudad> &todas() const { return lista; }

    const ZonaCiudad *porId(const std::string &id) const;
    const ZonaCiudad *porPunto(double lat, double lng) const;

    /** Departamento "dueño" de una zona para una emergencia concreta. */
    bool departamentoOperaEn(const std::string &departamento,
                             const std::string &zonaId) const;

    bool dentroDelMapa(double lat, double lng) const;

    coordenadas aCuadricula(double lat, double lng) const;
    std::pair<double, double> aGeografico(const coordenadas &ubicacion) const;

    /** Punto aleatorio dentro del polígono de la zona (rechazo sobre el bbox). */
    std::pair<double, double> puntoAleatorioEnZona(const ZonaCiudad &zona,
                                                   std::mt19937_64 &generador) const;

    /** Zona elegida al azar, ponderada por población. */
    const ZonaCiudad *zonaPonderada(std::mt19937_64 &generador,
                                    const std::string &departamento = "") const;

    nlohmann::json aJson() const;

    double norte() const { return norte_; }
    double sur() const { return sur_; }
    double oeste() const { return oeste_; }
    double este() const { return este_; }
    const std::string &ciudad() const { return nombreCiudad; }
};

#endif // ZONAS_CIUDAD_H
