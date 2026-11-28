#ifndef AUDITORIA_H
#define AUDITORIA_H

#include <mutex>
#include <string>

#include <nlohmann/json.hpp>

/**
 * @brief Persistencia y registro de auditoría en PostgreSQL.
 *
 * El motor C++ es la fuente de verdad: guarda el estado operativo (emergencias,
 * unidades y encuestas) y escribe eventos de negocio en `auditoria.eventos`.
 * Los triggers de la base añaden además el cambio de cada fila.
 *
 * Si `DATABASE_URL` no está definida (o el binario se compiló sin libpq) la
 * clase funciona en modo no-op: el sistema sigue operando y `/api/salud`
 * informa `auditoria: false`.
 */
class Auditoria {
public:
    Auditoria();
    ~Auditoria();

    Auditoria(const Auditoria &) = delete;
    Auditoria &operator=(const Auditoria &) = delete;

    /** Abre la conexión. Devuelve false si no hay URL o no se pudo conectar. */
    bool configurar(const std::string &url);
    bool activa() const;
    bool conectada() const;
    std::string estado() const;
    std::string ultimoError() const;

    void registrar(const std::string &actor, const std::string &tipo,
                   const std::string &entidad, const std::string &entidadId,
                   const nlohmann::json &datos, int severidad = 0,
                   const std::string &descripcion = "");

    bool guardarEmergencia(const nlohmann::json &item);
    bool guardarUnidad(const nlohmann::json &item);
    bool guardarAtencion(const nlohmann::json &item);
    bool eliminarAtencion(const std::string &emergenciaId,
                          const std::string &departamento, bool cancelada = true);
    bool marcarAtencionesInterrumpidas();
    bool guardarEncuesta(const nlohmann::json &item);
    bool eliminarEncuesta(const std::string &id);
    bool limpiarEstado();

    nlohmann::json cargarEmergencias();
    nlohmann::json cargarUnidades();
    nlohmann::json cargarEncuestas();

    nlohmann::json consultarEventos(const std::string &tipo, const std::string &entidad,
                                    const std::string &entidadId, const std::string &texto,
                                    int limite, int desplazamiento);
    nlohmann::json resumenEventos();
    std::string exportarCsv(const std::string &tipo, const std::string &entidad,
                            const std::string &entidadId, const std::string &texto);

private:
    mutable std::mutex mutex;
    std::string url_;
    std::string error_;
    bool activa_ = false;
    bool conectada_ = false;
    void *conexion_ = nullptr; // PGconn*

    bool conectarSinBloqueo();
    void desconectarSinBloqueo();
    bool ejecutar(const std::string &sql);
    std::string consultarEscalar(const std::string &sql);
};

#endif // AUDITORIA_H
