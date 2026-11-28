#ifndef GESTOR_RECURSOS_H
#define GESTOR_RECURSOS_H

#include <algorithm>
#include <map>
#include <queue>
#include <string>
#include <vector>
#include "model/Ruta.h"
#include "model/unidad.h"
#include "model/usuario.h"
#include "service/GrafoVial.h"


enum class ResultadoAsignacion {
    Asignada,
    SinUnidadesLibres,
    SinRutaVial
};

enum class EstadoAtencion {
    EnCamino,
    Atendiendo
};

struct UnidadVista {
    std::string departamento;
    std::string id;
    int x;
    int y;
    double efectividad;
    double velocidad;
    bool asignada;
};

/** Vista pública de una atención en curso (para el panel y la auditoría). */
struct AtencionVista {
    std::string idUsuario;
    std::string idUnidad;
    std::string departamento;
    double tiempoLlegadaRestante = 0.0;
    double tiempoAtencionRestante = 0.0;
    double tiempoLlegadaInicial = 0.0;
    Ruta ruta;
    EstadoAtencion estado = EstadoAtencion::EnCamino;
};

struct AtencionCompletada {
    std::string idUsuario;
    std::string idUnidad;
    std::string departamento;
};

class GestorRecursos {
    private:
        // Mapa que asocia un departamento las unidades asociadas a este.
        struct AtencionActiva {
            std::string idUsuario;
            std::string idUnidad;
            std::string departamento;

            double tiempoLlegadaRestante;
            double tiempoAtencionRestante;
            double tiempoLlegadaInicial = 0.0;

            Ruta ruta;
            coordenadas origen;
            coordenadas destino;

            EstadoAtencion estado;
        };
        std::map<std::string, std::vector<Unidad>> recursos;
        std::vector<AtencionActiva> atencionesActivas; // Vector que almacena las atenciones activas

        // Red vial (no es propiedad del gestor). La necesita asignarUnidadVial; las
        // sobrecargas antiguas de asignarUnidad no la usan.
        const GrafoVial *mapa = nullptr;

        // Radio de enganche de un punto a la red vial. La ciudad usa un radio más
        // amplio que el valor de laboratorio de RADIO_ENGANCHE_KM.
        double radioEngancheKm = RADIO_ENGANCHE_KM;

    public:
        // Constructor
        GestorRecursos();

        // Fija (o quita con nullptr) la red vial que usa asignarUnidadVial.
        void setMapa(const GrafoVial *nuevoMapa);

        // Ajusta el radio con el que un punto se engancha a la red vial.
        void setRadioEnganche(double km);

        // Métodos principales


        void registrarUnidad(std::string departamento, std::string id, double efectividad, double velocidad);
        void registrarUnidad(std::string departamento, std::string id, double efectividad,
                             double velocidad, const coordenadas &ubicacion);
        void eliminarUnidad(const std::string& departamento, const std::string& id);


        // Métodos para asignar y liberar unidades
        // Modo euclidiano original (consola y demo_colas): elige por línea recta y NO
        // usa el mapa. El servidor no lo llama; usa asignarUnidadVial.
        bool asignarUnidad( Usuario& usuario);
        bool asignarUnidad(Usuario& usuario, std::string& idUnidad);

        // Asignación por calles (la que usa el servidor). Exige un mapa vial: sin él
        // lanza std::logic_error (error de configuración), nunca recurre a la
        // distancia euclidiana. Una unidad solo es candidata si es de velocidad
        // finita y positiva, está a <= RADIO_ENGANCHE_KM de un nodo y existe un camino
        // (respetando el sentido de las calles) hasta la emergencia. Gana la de menor
        // tiempo total. En `ruta` queda el trazado unidad -> emergencia (con sus km
        // reales) y en `etaMin` los minutos de viaje.
        //   Asignada          -> hay unidad; `idUnidad`, `ruta` y `etaMin` quedan listos.
        //   SinUnidadesLibres -> no hay ninguna unidad libre en el departamento.
        //   SinRutaVial       -> hay unidades libres, pero ninguna tiene ruta válida
        //                        (o la emergencia está fuera de la red vial).
        ResultadoAsignacion asignarUnidadVial(Usuario& usuario, std::string& idUnidad,
                                              Ruta& ruta, double& etaMin);
        bool liberarUnidad(std::string& idUnidad);

        // Marca una unidad como asignada o libre sin pasar por una atención (se usa
        // al rehidratar el estado desde PostgreSQL).
        bool marcarAsignada(const std::string& idUnidad, bool asignada);

        // MǸtodos para consultar el estado de las unidades
        int unidadesDisponibles(const std::string& departamento) const;
        std::vector<UnidadVista> listarUnidades() const;
        void infoUnidad(const std::string& departamento, const std::string& idUnidad) const;
        
        //Unidad obtenerUnidad(std::string nombreDepartamento, Unidad unidad);
        void avanzarTiempo(double minutos); // Método para simular la atención de un usuario, actualizando el estado de la unidad y el tiempo de resolución

        // Avanza el reloj y devuelve las atenciones que terminaron en este intervalo.
        // El llamador (ServicioOperaciones) las usa para marcar la emergencia como
        // atendida y escribir el evento de auditoría.
        std::vector<AtencionCompletada> avanzarTiempoConEventos(double minutos);

        // Copia de las atenciones activas para exponerlas en la API.
        std::vector<AtencionVista> listarAtencionesActivas() const;

        bool atencionActiva(const std::string& idUsuario,
                            const std::string& departamento) const;

        // Termina una atención concreta (manual o automática), libera la unidad y
        // devuelve su identificador.
        bool finalizarAtencion(const std::string& idUsuario,
                               const std::string& departamento,
                               std::string& idUnidad);

        // Mueve cada unidad asignada a lo largo de su ruta según el progreso de la
        // atención. Se llama en cada paso automático para que el panel vea el
        // desplazamiento real de los equipos.
        void actualizarPosiciones();

};

#endif // GESTOR_RECURSOS_H