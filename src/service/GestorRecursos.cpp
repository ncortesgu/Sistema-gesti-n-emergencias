#include <cmath>
#include <stdexcept>
#include <utility>
#include "../../include/service/GestorRecursos.h"


// Constructor
GestorRecursos::GestorRecursos() = default;


// Registrar una unidad en un departamento
void GestorRecursos::registrarUnidad(
    std::string departamento,
    std::string id,
    double efectividad,
    double velocidad
) {
    // Una unidad sin velocidad válida no puede desplazarse: se rechaza al registrarla.
    if (!std::isfinite(velocidad) || velocidad <= 0.0) {
        throw std::invalid_argument(
            "La velocidad de la unidad debe ser un número finito mayor que cero."
        );
    }

    // Crear el departamento si todavía no existe.
    auto& unidades = recursos[departamento];

    // Evitar identificadores duplicados en todo el sistema.
    for (const auto& par : recursos) {
        for (const auto& unidad : par.second) {
            if (unidad.getId() == id) {
                throw std::invalid_argument(
                    "Ya existe una unidad con ese identificador."
                );
            }
        }
    }

    unidades.emplace_back(id, efectividad, velocidad);
}


// Eliminar una unidad si existe y no está asignada
void GestorRecursos::eliminarUnidad(
    const std::string& departamento,
    const std::string& id
) {
    auto itDepartamento = recursos.find(departamento);

    if (itDepartamento == recursos.end()) {
        return;
    }

    auto& unidades = itDepartamento->second;

    auto itUnidad = std::find_if(
        unidades.begin(),
        unidades.end(),
        [&id](const Unidad& unidad) {
            return unidad.getId() == id;
        }
    );

    if (itUnidad == unidades.end()) {
        return;
    }

    if (itUnidad->isAsignada()) {
        std::cout << "No se puede eliminar una unidad asignada.\n";
        return;
    }

    unidades.erase(itUnidad);
}


// Contar las unidades disponibles de un departamento
int GestorRecursos::unidadesDisponibles(
    const std::string& departamento
) const {
    auto itDepartamento = recursos.find(departamento);

    if (itDepartamento == recursos.end()) {
        return 0;
    }

    int cantidad = 0;

    for (const auto& unidad : itDepartamento->second) {
        if (!unidad.isAsignada()) {
            ++cantidad;
        }
    }

    return cantidad;
}


void GestorRecursos::registrarUnidad(
    std::string departamento,
    std::string id,
    double efectividad,
    double velocidad,
    const coordenadas &ubicacion
) {
    registrarUnidad(departamento, id, efectividad, velocidad);
    auto &unidades = recursos[departamento];
    unidades.back().setUbicacion(ubicacion);
}

// Asignar la mejor unidad disponible al usuario
bool GestorRecursos::asignarUnidad(Usuario& usuario) {
    std::string idUnidad;
    return asignarUnidad(usuario, idUnidad);
}

void GestorRecursos::setMapa(const GrafoVial *nuevoMapa) {
    mapa = nuevoMapa;
}

void GestorRecursos::setRadioEnganche(double km) {
    if (!std::isfinite(km) || km <= 0.0) {
        throw std::invalid_argument("El radio de enganche debe ser finito y positivo.");
    }
    radioEngancheKm = km;
}

bool GestorRecursos::asignarUnidad(Usuario& usuario, std::string& idUnidad) {
    const std::string departamento = usuario.getDepartamento();

    auto itDepartamento = recursos.find(departamento);

    if (itDepartamento == recursos.end()) {
        return false;
    }

    Unidad* mejorUnidad = nullptr;
    double mejorTiempo = 0.0;

    for (auto& unidad : itDepartamento->second) {
        if (unidad.isAsignada()) {
            continue;
        }

        double tiempo = unidad.calcularTiempoTotalEstimado(usuario);

        if (mejorUnidad == nullptr || tiempo < mejorTiempo) {
            mejorUnidad = &unidad;
            mejorTiempo = tiempo;
        }
    }

    if (mejorUnidad == nullptr) {
        return false;
    }

    // Calcular por separado el tiempo de desplazamiento.
    double distancia =
        mejorUnidad->calcularDistancia(usuario.getUbicacion());

    double tiempoLlegada =
        60.0 * distancia / mejorUnidad->getVelocidad();

    // El tiempo total incluye desplazamiento y resolución.
    double tiempoResolucion = mejorTiempo - tiempoLlegada;

    if (tiempoResolucion < 0.0) {
        tiempoResolucion = 0.0;
    }

    mejorUnidad->setAsignada(true);
    idUnidad = mejorUnidad->getId();

    AtencionActiva atencion{
        usuario.getId(),
        mejorUnidad->getId(),
        usuario.getDepartamento(),
        tiempoLlegada,
        tiempoResolucion,
        EstadoAtencion::EnCamino
    };

    atencionesActivas.push_back(atencion);

    return true;
}


ResultadoAsignacion GestorRecursos::asignarUnidadVial(Usuario& usuario, std::string& idUnidad,
                                                      Ruta& ruta, double& etaMin) {
    if (mapa == nullptr || mapa->vacio() || !mapa->tieneZona()) {
        throw std::logic_error(
            "Configuración incompleta: no hay un mapa vial válido; no se asigna por distancia euclidiana.");
    }

    auto itDepartamento = recursos.find(usuario.getDepartamento());
    if (itDepartamento == recursos.end()) {
        return ResultadoAsignacion::SinUnidadesLibres;
    }

    // Nodo de la emergencia: -1 si queda a más de radioEngancheKm de toda calle.
    const int nodoEmergencia =
        mapa->nodoMasCercano(usuario.getUbicacion(), radioEngancheKm);

    Unidad* mejorUnidad = nullptr;
    double mejorTiempo = 0.0;
    double mejorLlegada = 0.0; // minutos de viaje de la mejor candidata
    ResultadoDijkstra mejorResultado;
    bool hayLibres = false;

    for (auto& unidad : itDepartamento->second) {
        if (unidad.isAsignada()) {
            continue;
        }
        hayLibres = true;

        // Sin ruta válida no hay candidata: se descarta, nunca se estima en línea recta.
        if (nodoEmergencia < 0) {
            continue;
        }
        const double velocidad = unidad.getVelocidad();
        if (!std::isfinite(velocidad) || velocidad <= 0.0) {
            continue;
        }
        const int nodoUnidad = mapa->nodoMasCercano(unidad.getUbicacion(), radioEngancheKm);
        if (nodoUnidad < 0) {
            continue; // la unidad está fuera de la red vial
        }

        // Dijkstra desde la unidad con el costo en minutos de ESA unidad: respeta el
        // sentido de las calles y el límite de velocidad de cada tramo.
        ResultadoDijkstra resultado =
            mapa->dijkstra(nodoUnidad, GrafoVial::costoTiempoMin(velocidad));
        if (!resultado.alcanzable(nodoEmergencia)) {
            continue; // no hay camino (dirigido) hasta la emergencia
        }
        const double llegada = resultado.costo[nodoEmergencia];
        const double tiempo = unidad.calcularTiempoTotalDesdeLlegada(llegada);

        if (mejorUnidad == nullptr || tiempo < mejorTiempo) {
            mejorUnidad = &unidad;
            mejorTiempo = tiempo;
            mejorLlegada = llegada;
            mejorResultado = std::move(resultado);
        }
    }

    if (!hayLibres) {
        return ResultadoAsignacion::SinUnidadesLibres;
    }
    if (mejorUnidad == nullptr) {
        return ResultadoAsignacion::SinRutaVial;
    }

    // Trazado unidad -> emergencia con sus km reales; los minutos vienen de Dijkstra.
    ruta = mapa->construirRuta(mejorResultado, nodoEmergencia);
    etaMin = mejorLlegada;

    double tiempoResolucion = mejorTiempo - mejorLlegada;
    if (tiempoResolucion < 0.0) {
        tiempoResolucion = 0.0;
    }

    mejorUnidad->setAsignada(true);
    idUnidad = mejorUnidad->getId();
    atencionesActivas.push_back(AtencionActiva{
        usuario.getId(), mejorUnidad->getId(), usuario.getDepartamento(), mejorLlegada,
        tiempoResolucion, EstadoAtencion::EnCamino});
    return ResultadoAsignacion::Asignada;
}


std::vector<UnidadVista> GestorRecursos::listarUnidades() const {
    std::vector<UnidadVista> lista;
    for (const auto &par : recursos) {
        for (const Unidad &unidad : par.second) {
            const coordenadas ubicacion = unidad.getUbicacion();
            lista.push_back(UnidadVista{
                par.first,
                unidad.getId(),
                ubicacion.getX(),
                ubicacion.getY(),
                unidad.getEfectividad(),
                unidad.getVelocidad(),
                unidad.isAsignada(),
            });
        }
    }
    return lista;
}

bool GestorRecursos::marcarAsignada(const std::string& idUnidad, bool asignada) {
    for (auto& par : recursos) {
        for (auto& unidad : par.second) {
            if (unidad.getId() == idUnidad) {
                unidad.setAsignada(asignada);
                return true;
            }
        }
    }
    return false;
}

// Liberar una unidad por su identificador
bool GestorRecursos::liberarUnidad(std::string& idUnidad) {
    for (auto& par : recursos) {
        for (auto& unidad : par.second) {
            if (unidad.getId() == idUnidad) {
                unidad.setAsignada(false);
                return true;
            }
        }
    }
    return false;
}


// Avanzar el reloj de la simulación
void GestorRecursos::avanzarTiempo(double minutos) {
    (void)avanzarTiempoConEventos(minutos);
}

std::vector<AtencionCompletada> GestorRecursos::avanzarTiempoConEventos(double minutos) {
    if (!std::isfinite(minutos) || minutos < 0.0) {
        throw std::invalid_argument(
            "El tiempo de avance no puede ser negativo."
        );
    }

    std::vector<AtencionCompletada> completadas;
    auto it = atencionesActivas.begin();

    while (it != atencionesActivas.end()) {
        double tiempoRestante = minutos;

        // Si la unidad todavía está en camino...
        if (it->estado == EstadoAtencion::EnCamino) {
            if (tiempoRestante < it->tiempoLlegadaRestante) {
                it->tiempoLlegadaRestante -= tiempoRestante;
                ++it;
                continue;
            }

            // La unidad llega durante este intervalo.
            tiempoRestante -= it->tiempoLlegadaRestante;
            it->tiempoLlegadaRestante = 0.0;
            it->estado = EstadoAtencion::Atendiendo;
        }

        // Descontar el tiempo de atención.
        if (it->estado == EstadoAtencion::Atendiendo) {
            if (tiempoRestante < it->tiempoAtencionRestante) {
                it->tiempoAtencionRestante -= tiempoRestante;
                ++it;
                continue;
            }
            completadas.push_back(AtencionCompletada{
                it->idUsuario, it->idUnidad, it->departamento});
            liberarUnidad(it->idUnidad);
            it = atencionesActivas.erase(it);
        }
    }
    return completadas;
}

std::vector<AtencionVista> GestorRecursos::listarAtencionesActivas() const {
    std::vector<AtencionVista> lista;
    lista.reserve(atencionesActivas.size());
    for (const AtencionActiva &atencion : atencionesActivas) {
        lista.push_back(AtencionVista{
            atencion.idUsuario,
            atencion.idUnidad,
            atencion.departamento,
            atencion.tiempoLlegadaRestante,
            atencion.tiempoAtencionRestante,
            atencion.estado,
        });
    }
    return lista;
}

bool GestorRecursos::atencionActiva(const std::string& idUsuario,
                                    const std::string& departamento) const {
    return std::any_of(
        atencionesActivas.begin(), atencionesActivas.end(),
        [&](const AtencionActiva &atencion) {
            return atencion.idUsuario == idUsuario &&
                   atencion.departamento == departamento;
        });
}

bool GestorRecursos::finalizarAtencion(const std::string& idUsuario,
                                       const std::string& departamento,
                                       std::string& idUnidad) {
    for (auto it = atencionesActivas.begin(); it != atencionesActivas.end(); ++it) {
        if (it->idUsuario != idUsuario || it->departamento != departamento) {
            continue;
        }
        idUnidad = it->idUnidad;
        liberarUnidad(idUnidad);
        atencionesActivas.erase(it);
        return true;
    }
    return false;
}

void GestorRecursos::infoUnidad(
    const std::string& departamento,
    const std::string& idUnidad
) const {
    auto itDepartamento = recursos.find(departamento);

    if (itDepartamento == recursos.end()) {
        std::cout << "Departamento no encontrado.\n";
        return;
    }

    for (const auto& unidad : itDepartamento->second) {
        if (unidad.getId() == idUnidad) {
            unidad.mostrarInformacion();
            return;
        }
    }

    std::cout << "Unidad no encontrada en el departamento especificado.\n";
}