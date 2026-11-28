#ifndef SERVICIO_OPERACIONES_H
#define SERVICIO_OPERACIONES_H

#include <map>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "model/Ruta.h"
#include "model/emergencia.h"
#include "service/GestorDepartamentos.h"
#include "service/GestorRecursos.h"
#include "service/GeneradorDatos.h"
#include "service/GrafoVial.h"

class ErrorOperacion : public std::runtime_error {
public:
    ErrorOperacion(int codigo, const std::string &mensaje)
        : std::runtime_error(mensaje), codigo(codigo) {}

    int getCodigo() const { return codigo; }

private:
    int codigo;
};

class ServicioOperaciones {
private:
    struct Registro {
        Emergencia emergencia;
        std::string reporteId;
        std::string informe;
        std::string justificacion;
        std::string origen;
        std::map<std::string, bool> atenciones;
        std::string unidad;
        bool tieneUbicacion;
        Ruta ruta;             // ruta de la unidad asignada hacia la emergencia
        double etaMin = -1.0;  // minutos de llegada; -1 si no hay ruta
    };

    mutable std::mutex mutex;
    GestorDepartamentos gestor;
    GestorRecursos recursos;
    GeneradorDatos generador;
    std::map<std::string, Registro> registros;
    std::string unidadesFile;
    int contador;

    // Red vial cargada desde config/mapa.json (obligatoria para asignar unidades).
    GrafoVial mapa;
    nlohmann::json mapaJson;   // descripción del mapa tal como la ve la API
    bool mapaCargado = false;

    static std::string normalizarDepartamento(const std::string &valor);
    static bool departamentoValido(const std::string &departamento);
    static int leerEntero(const nlohmann::json &datos, const char *clave,
                          const nlohmann::json &alternativa, int defecto);
    static double leerDouble(const nlohmann::json &datos, const char *clave,
                             const nlohmann::json &alternativa, double defecto);
    static std::string leerTexto(const nlohmann::json &datos, const char *clave,
                                 const nlohmann::json &alternativa);
    nlohmann::json aJson(const Registro &registro) const;
    void cargarUnidadesSinBloqueo(const std::string &ruta);
    void guardarUnidadesSinBloqueo() const;

public:
    ServicioOperaciones();

    void cargarUnidades(const std::string &ruta);
    // Carga la red vial. Si el archivo no existe o es inválido, devuelve false y lo
    // explica por consola. Sin mapa el servicio NO asigna unidades (atender responde
    // 503): no hay respaldo por distancia euclidiana.
    bool cargarMapa(const std::string &ruta);
    // Descripción del mapa para el panel: {"cargado": false} si no hay mapa.
    nlohmann::json obtenerMapa() const;
    nlohmann::json crearEmergencia(const nlohmann::json &datos);
    nlohmann::json listarEmergencias(const std::string &estado,
                                     const std::string &departamento) const;
    nlohmann::json obtenerEmergencia(const std::string &id) const;
    nlohmann::json atender(const std::string &id, const std::string &departamento,
                           bool atendida);
    nlohmann::json registrarUnidad(const std::string &departamento,
                                   const std::string &id, int x, int y,
                                   double efectividad, double velocidad);
    nlohmann::json listarUnidades() const;
    bool liberarUnidad(const std::string &id);
    void reiniciar();
};

#endif // SERVICIO_OPERACIONES_H
