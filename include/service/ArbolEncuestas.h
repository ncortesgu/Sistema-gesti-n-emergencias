#ifndef ARBOL_ENCUESTAS_H
#define ARBOL_ENCUESTAS_H

#include "model/Encuesta.h"
#include <vector>
#include <string>

struct NodoEncuesta {
    Encuesta dato;
    NodoEncuesta* izquierdo;
    NodoEncuesta* derecho;

    NodoEncuesta(const Encuesta& e)
        : dato(e), izquierdo(nullptr), derecho(nullptr) {}
};

class ArbolEncuestas {
private:
    NodoEncuesta* raiz;
    int cantidad;

    bool esMenor(const Encuesta& a, const Encuesta& b) const;
    bool esIgual(const Encuesta& a, const Encuesta& b) const;
    NodoEncuesta* insertarRec(NodoEncuesta* nodo, const Encuesta& e);
    const Encuesta* buscarRec(NodoEncuesta* nodo, int calificacion, const std::string& id) const;
    NodoEncuesta* encontrarMinNodo(NodoEncuesta* nodo) const;
    void inordenRec(NodoEncuesta* nodo, std::vector<Encuesta>& resultado) const;
    void rangoRec(NodoEncuesta* nodo, int minCal, int maxCal, std::vector<Encuesta>& resultado) const;
    NodoEncuesta* eliminarRec(NodoEncuesta* nodo, int calificacion, const std::string& id, bool& eliminado);
    void liberar(NodoEncuesta* nodo);

public:
    ArbolEncuestas();
    ~ArbolEncuestas();

    void insertar(const Encuesta& e);
    const Encuesta* buscar(int calificacion, const std::string& id) const;
    const Encuesta* obtenerMinimo() const;
    const Encuesta* obtenerMaximo() const;
    std::vector<Encuesta> obtenerOrdenadas() const;
    std::vector<Encuesta> buscarPorRango(int minCal, int maxCal) const;
    bool eliminar(int calificacion, const std::string& id);
    int getCantidad() const;
};

#endif