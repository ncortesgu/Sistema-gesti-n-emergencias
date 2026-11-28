#ifndef SERVICIO_OPERACIONES_H
#define SERVICIO_OPERACIONES_H

#include <atomic>
#include <map>
#include <mutex>
#include <random>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>

#include "model/Ruta.h"
#include "model/emergencia.h"
#include "service/Auditoria.h"
#include "service/GestorDepartamentos.h"
#include "service/GestorRecursos.h"
#include "service/GeneradorDatos.h"
#include "service/GrafoVial.h"
#include "service/SimuladorEmergencias.h"
#include "service/ZonasCiudad.h"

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
        std::string zonaId;
        std::string zonaNombre;
        bool simulada = false;
    };

    mutable std::mutex mutex;
    GestorDepartamentos gestor;
    GestorRecursos recursos;
    GeneradorDatos generador;
    std::map<std::string, Registro> registros;
    std::string unidadesFile;
    int contador;

    // Red vial y zonas cargadas desde config/mapa.json.
    GrafoVial mapa;
    ZonasCiudad zonas;
    nlohmann::json mapaJson;
    bool mapaCargado = false;

    SimuladorEmergencias simulador;
    mutable Auditoria auditoria;
    std::mt19937_64 rngFlota;

    // Simulación en segundo plano.
    std::mutex simMutex;
    std::thread simHilo;
    std::atomic<bool> simActiva{false};
    std::atomic<bool> simDetener{false};
    std::atomic<int> simIntervalo{15};
    std::atomic<long long> simGeneradas{0};
    std::atomic<long long> simInicioEpoch{0};

    // Automatización: despacho de unidades y resolución de atenciones.
    std::mutex autoMutex;
    std::thread autoHilo;
    std::atomic<bool> autoActiva{false};
    std::atomic<bool> autoDetener{false};
    std::atomic<double> autoMinutosPorSegundo{1.0};
    std::atomic<long long> autoDespachos{0};
    std::atomic<long long> autoResueltas{0};

    void hiloAutomatizacion();
    void despacharSinBloqueo();
    void resolverSinBloqueo(double minutos);
    nlohmann::json despachosDe(const std::string &id) const;
    nlohmann::json estadoAutomatizacionSinBloqueo() const;

    static std::string normalizarDepartamento(const std::string &valor);
    static bool departamentoValido(const std::string &departamento);
    static int leerEntero(const nlohmann::json &datos, const char *clave,
                          const nlohmann::json &alternativa, int defecto);
    static double leerDouble(const nlohmann::json &datos, const char *clave,
                             const nlohmann::json &alternativa, double defecto);
    static std::string leerTexto(const nlohmann::json &datos, const char *clave,
                                 const nlohmann::json &alternativa);
    nlohmann::json aJson(const Registro &registro) const;
    nlohmann::json unidadAJson(const UnidadVista &unidad) const;
    nlohmann::json crearEmergenciaSinBloqueo(const nlohmann::json &datos);
    void rehidratarEmergencia(const nlohmann::json &item);
    void cargarUnidadesSinBloqueo(const std::string &ruta);
    void guardarUnidadesSinBloqueo() const;
    void hiloSimulacion();
    std::pair<double, double> puntoEnZona(const ZonaCiudad &zona);
    std::string zonaDe(double lat, double lng) const;

public:
    ServicioOperaciones();
    ~ServicioOperaciones();

    void cargarUnidades(const std::string &ruta);
    // Carga la red vial y las zonas. Sin mapa el servicio NO asigna unidades
    // (atender responde 503): no hay respaldo por distancia euclidiana.
    bool cargarMapa(const std::string &ruta);
    nlohmann::json obtenerMapa() const;

    void configurarAuditoria(const std::string &url);
    nlohmann::json estadoAuditoria() const;
    nlohmann::json obtenerAuditoria(const std::string &tipo, const std::string &entidad,
                                    const std::string &entidadId, const std::string &texto,
                                    int limite, int desplazamiento) const;
    nlohmann::json resumenAuditoria() const;
    std::string exportarAuditoriaCsv(const std::string &tipo, const std::string &entidad,
                                     const std::string &entidadId,
                                     const std::string &texto) const;

    nlohmann::json crearEmergencia(const nlohmann::json &datos);
    nlohmann::json listarEmergencias(const std::string &estado,
                                     const std::string &departamento) const;
    nlohmann::json obtenerEmergencia(const std::string &id) const;
    nlohmann::json atender(const std::string &id, const std::string &departamento,
                           bool atendida);
    nlohmann::json registrarUnidad(const std::string &departamento,
                                   const std::string &id, int x, int y,
                                   double efectividad, double velocidad,
                                   double lat = -1.0, double lng = -1.0);
    nlohmann::json listarUnidades() const;
    bool liberarUnidad(const std::string &id);
    void reiniciar();

    // Simulación, flota aleatoria y rehidratación.
    nlohmann::json generarEmergencias(int cantidad, const std::string &zona = "");
    nlohmann::json iniciarSimulacion(int intervaloSegundos);
    nlohmann::json detenerSimulacion();
    nlohmann::json estadoSimulacion() const;
    nlohmann::json regenerarFlota(int unidadesPorDepartamento, bool persistir);
    nlohmann::json inicializarOperacion(int unidadesPorDepartamento,
                                        int emergenciasIniciales);
    nlohmann::json cargarEstadoDesdeBD();

    // Auto-despacho y auto-resolución de atenciones.
    nlohmann::json iniciarAutomatizacion(double minutosPorSegundo = 1.0);
    nlohmann::json detenerAutomatizacion();
    nlohmann::json estadoAutomatizacion() const;
    nlohmann::json pasoAutomatizacion(double minutos = 1.0);

    // Encuestas (se persisten desde el servidor, que es dueño del ABB).
    nlohmann::json guardarEncuesta(const nlohmann::json &datos);
    bool eliminarEncuesta(const std::string &id);
    nlohmann::json listarEncuestas() const;
};

#endif // SERVICIO_OPERACIONES_H
