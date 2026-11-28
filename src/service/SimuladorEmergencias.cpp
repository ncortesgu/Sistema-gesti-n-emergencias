#include "../../include/service/SimuladorEmergencias.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace {

const std::array<std::string, 4> DEPARTAMENTOS = {"bomberos", "policia", "ambulancia",
                                                  "defensa_civil"};

} // namespace

SimuladorEmergencias::SimuladorEmergencias() : generador(std::random_device{}()) {
    plantillas = {
        {"bomberos", "Se reporta humo y llamas en una vivienda; hay personas en el interior."},
        {"bomberos", "Incendio de un vehículo en una vía principal, con riesgo de propagación."},
        {"bomberos", "Olor a gas y fuga en un edificio residencial; los vecinos están evacuando."},
        {"bomberos", "Rescate de una persona atrapada tras el colapso de una estructura."},
        {"policia", "Robo con arma a un transeúnte en la entrada de un conjunto residencial."},
        {"policia", "Riña con varias personas agrediéndose en un espacio público."},
        {"policia", "Vehiculo abandonado bloqueando un carril y generando congestión."},
        {"policia", "Intento de hurto a un establecimiento; el sospechoso huyó a pie."},
        {"ambulancia", "Persona mayor con dolor en el pecho y dificultad para respirar."},
        {"ambulancia", "Motociclista herido tras una caída; presenta golpes en brazos y piernas."},
        {"ambulancia", "Menor de edad con fiebre alta y convulsiones en su casa."},
        {"ambulancia", "Embarazada con contracciones y sangrado; requiere traslado urgente."},
        {"defensa_civil", "Deslizamiento de tierra que dejó una vivienda en riesgo."},
        {"defensa_civil", "Árbol de gran tamaño caído sobre una vía y cables de energía."},
        {"defensa_civil", "Inundación repentina en un barrio; varias familias necesitan ayuda."},
        {"defensa_civil", "Vientos fuertes afectaron techos y una comunidad pide evaluación."},
    };
}

int SimuladorEmergencias::enteroEntre(int minimo, int maximo) {
    std::uniform_int_distribution<int> distribucion(minimo, maximo);
    return distribucion(generador);
}

double SimuladorEmergencias::realEntre(double minimo, double maximo) {
    std::uniform_real_distribution<double> distribucion(minimo, maximo);
    return distribucion(generador);
}

int SimuladorEmergencias::severidadPonderada() {
    // 1 crítica 5 %, 2 alta 15 %, 3 media 35 %, 4 baja 30 %, 5 informativa 15 %.
    const std::array<int, 100> pesos = [] {
        std::array<int, 100> valores{};
        int posicion = 0;
        for (int i = 0; i < 5; ++i) valores[posicion++] = 1;
        for (int i = 0; i < 15; ++i) valores[posicion++] = 2;
        for (int i = 0; i < 35; ++i) valores[posicion++] = 3;
        for (int i = 0; i < 30; ++i) valores[posicion++] = 4;
        while (posicion < 100) valores[posicion++] = 5;
        return valores;
    }();
    return pesos[static_cast<std::size_t>(enteroEntre(0, 99))];
}

std::string SimuladorEmergencias::comentario(const std::string &departamento) {
    std::vector<std::string> candidatos;
    for (const Plantilla &plantilla : plantillas) {
        if (plantilla.departamento == departamento) {
            candidatos.push_back(plantilla.texto);
        }
    }
    if (candidatos.empty()) {
        return "Reporte ciudadano que requiere verificación en el terreno.";
    }
    return candidatos[static_cast<std::size_t>(enteroEntre(0, candidatos.size() - 1))];
}

std::pair<double, double> SimuladorEmergencias::ubicacionEnZona(const ZonaCiudad &zona,
                                                                const GrafoVial &mapa) {
    // Preferir un nodo vial dentro de la zona y desplazarse unos metros: así la
    // emergencia siempre queda dentro del radio de enganche de Dijkstra.
    const int nodos = mapa.cantidadNodos();
    for (int intento = 0; intento < 600 && nodos > 0; ++intento) {
        const int id = enteroEntre(0, nodos - 1);
        const NodoVial &nodo = mapa.obtenerNodo(id);
        if (!zona.contiene(nodo.lat, nodo.lng)) {
            continue;
        }
        const double lat = nodo.lat + realEntre(-0.00035, 0.00035);
        const double lng = nodo.lng + realEntre(-0.00035, 0.00035);
        if (zona.contiene(lat, lng)) {
            return {lat, lng};
        }
        return {nodo.lat, nodo.lng};
    }
    return {zona.centroLat, zona.centroLng};
}

nlohmann::json SimuladorEmergencias::generar(const ZonasCiudad &zonas, const GrafoVial &mapa,
                                             const std::string &zonaForzada) {
    const ZonaCiudad *zona = nullptr;
    if (!zonaForzada.empty()) {
        zona = zonas.porId(zonaForzada);
    }
    if (zona == nullptr) {
        zona = zonas.zonaPonderada(generador);
    }
    if (zona == nullptr) {
        return nlohmann::json::object();
    }

    std::string departamento;
    if (!zona->departamentos.empty()) {
        departamento =
            zona->departamentos[static_cast<std::size_t>(
                enteroEntre(0, static_cast<int>(zona->departamentos.size()) - 1))];
    } else {
        departamento = DEPARTAMENTOS[static_cast<std::size_t>(enteroEntre(0, 3))];
    }

    const int severidad = severidadPonderada();
    std::vector<std::string> departamentos = {departamento};

    // Apoyo: en emergencias graves suele acudir otro organismo de la misma zona.
    if (severidad <= 2) {
        for (const std::string &posible : zona->departamentos) {
            if (posible != departamento && enteroEntre(0, 100) < 35) {
                departamentos.push_back(posible);
                break;
            }
        }
        if (severidad == 1 && departamento != "ambulancia" &&
            std::find(departamentos.begin(), departamentos.end(), "ambulancia") ==
                departamentos.end() &&
            enteroEntre(0, 100) < 40) {
            departamentos.push_back("ambulancia");
        }
    }

    const auto [lat, lng] = ubicacionEnZona(*zona, mapa);
    const std::string texto =
        comentario(departamento) + " Reportado en " + zona->nombre + ".";

    nlohmann::json datos;
    datos["texto"] = texto;
    datos["severidad"] = severidad;
    datos["departamentos"] = departamentos;
    datos["lat"] = lat;
    datos["lng"] = lng;
    datos["zona"] = zona->id;
    datos["origen"] = "simulacion";
    datos["proveedor"] = "simulacion";
    datos["modelo"] = "generador-sge";
    datos["confianza"] = realEntre(0.86, 0.99);
    datos["informe"] = "Reporte sintético generado para el entrenamiento del centro de mando.";
    datos["justificacion"] =
        "La localidad " + zona->nombre + " está asignada a " + departamento + ".";
    return datos;
}
