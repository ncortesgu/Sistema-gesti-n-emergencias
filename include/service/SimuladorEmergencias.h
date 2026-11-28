#ifndef SIMULADOR_EMERGENCIAS_H
#define SIMULADOR_EMERGENCIAS_H

#include <random>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "service/GrafoVial.h"
#include "service/ZonasCiudad.h"

/**
 * @brief Genera reportes de emergencia aleatorios pero coherentes con la ciudad:
 * elige una localidad ponderada por población, un departamento que opera allí,
 * una vía cercana como ubicación y una severidad con distribución realista.
 *
 * No toca el estado del sistema: devuelve el JSON que `ServicioOperaciones`
 * encola por el mismo camino que un reporte del panel.
 */
class SimuladorEmergencias {
private:
    struct Plantilla {
        std::string departamento;
        std::string texto;
    };

    std::mt19937_64 generador;
    std::vector<Plantilla> plantillas;

    int enteroEntre(int minimo, int maximo);
    double realEntre(double minimo, double maximo);
    int severidadPonderada();
    std::string comentario(const std::string &departamento);
    std::pair<double, double> ubicacionEnZona(const ZonaCiudad &zona, const GrafoVial &mapa);

public:
    SimuladorEmergencias();

    /** Reporte listo para `POST /api/emergencias` (texto, severidad, departamentos,
     *  lat/lng y zona). Si `zonaForzada` no está vacía se usa esa localidad. */
    nlohmann::json generar(const ZonasCiudad &zonas, const GrafoVial &mapa,
                           const std::string &zonaForzada = "");
};

#endif // SIMULADOR_EMERGENCIAS_H
