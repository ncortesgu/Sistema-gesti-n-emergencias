#include "service/ArbolEncuestas.h"

ArbolEncuestas::ArbolEncuestas() : raiz(nullptr), cantidad(0) {}

ArbolEncuestas::~ArbolEncuestas() {
    liberar(raiz);
}

void ArbolEncuestas::liberar(NodoEncuesta* nodo) {
    if (!nodo) return;
    liberar(nodo->izquierdo);
    liberar(nodo->derecho);
    delete nodo;
}

bool ArbolEncuestas::esMenor(const Encuesta& a, const Encuesta& b) const {
    if (a.getCalificacion() != b.getCalificacion()) {
        return a.getCalificacion() < b.getCalificacion();
    }
    return a.getId() < b.getId();
}

bool ArbolEncuestas::esIgual(const Encuesta& a, const Encuesta& b) const {
    return a.getCalificacion() == b.getCalificacion() && a.getId() == b.getId();
}

void ArbolEncuestas::insertar(const Encuesta& e) {
    raiz = insertarRec(raiz, e);
}

NodoEncuesta* ArbolEncuestas::insertarRec(NodoEncuesta* nodo, const Encuesta& e) {
    if (!nodo) {
        cantidad++;
        return new NodoEncuesta(e);
    }
    if (esMenor(e, nodo->dato)) {
        nodo->izquierdo = insertarRec(nodo->izquierdo, e);
    } else if (!esIgual(e, nodo->dato)) {
        nodo->derecho = insertarRec(nodo->derecho, e);
    }
    return nodo;
}

const Encuesta* ArbolEncuestas::buscar(int calificacion, const std::string& id) const {
    return buscarRec(raiz, calificacion, id);
}

const Encuesta* ArbolEncuestas::buscarRec(NodoEncuesta* nodo, int calificacion, const std::string& id) const {
    if (!nodo) return nullptr;

    if (calificacion == nodo->dato.getCalificacion() && id == nodo->dato.getId()) {
        return &(nodo->dato);
    }

    bool irIzquierda = (calificacion < nodo->dato.getCalificacion()) ||
                       (calificacion == nodo->dato.getCalificacion() && id < nodo->dato.getId());

    return irIzquierda ? buscarRec(nodo->izquierdo, calificacion, id)
                       : buscarRec(nodo->derecho, calificacion, id);
}

NodoEncuesta* ArbolEncuestas::encontrarMinNodo(NodoEncuesta* nodo) const {
    NodoEncuesta* actual = nodo;
    while (actual && actual->izquierdo) {
        actual = actual->izquierdo;
    }
    return actual;
}

const Encuesta* ArbolEncuestas::obtenerMinimo() const {
    NodoEncuesta* minNodo = encontrarMinNodo(raiz);
    return minNodo ? &(minNodo->dato) : nullptr;
}

const Encuesta* ArbolEncuestas::obtenerMaximo() const {
    NodoEncuesta* actual = raiz;
    if (!actual) return nullptr;
    while (actual->derecho) {
        actual = actual->derecho;
    }
    return &(actual->dato);
}

std::vector<Encuesta> ArbolEncuestas::obtenerOrdenadas() const {
    std::vector<Encuesta> resultado;
    inordenRec(raiz, resultado);
    return resultado;
}

void ArbolEncuestas::inordenRec(NodoEncuesta* nodo, std::vector<Encuesta>& resultado) const {
    if (!nodo) return;
    inordenRec(nodo->izquierdo, resultado);
    resultado.push_back(nodo->dato);
    inordenRec(nodo->derecho, resultado);
}

std::vector<Encuesta> ArbolEncuestas::buscarPorRango(int minCal, int maxCal) const {
    std::vector<Encuesta> resultado;
    rangoRec(raiz, minCal, maxCal, resultado);
    return resultado;
}

void ArbolEncuestas::rangoRec(NodoEncuesta* nodo, int minCal, int maxCal, std::vector<Encuesta>& resultado) const {
    if (!nodo) return;

    int calActual = nodo->dato.getCalificacion();

    if (calActual >= minCal) {
        rangoRec(nodo->izquierdo, minCal, maxCal, resultado);
    }

    if (calActual >= minCal && calActual <= maxCal) {
        resultado.push_back(nodo->dato);
    }

    if (calActual <= maxCal) {
        rangoRec(nodo->derecho, minCal, maxCal, resultado);
    }
}

bool ArbolEncuestas::eliminar(int calificacion, const std::string& id) {
    bool eliminado = false;
    raiz = eliminarRec(raiz, calificacion, id, eliminado);
    if (eliminado) cantidad--;
    return eliminado;
}

NodoEncuesta* ArbolEncuestas::eliminarRec(NodoEncuesta* nodo, int calificacion, const std::string& id, bool& eliminado) {
    if (!nodo) return nullptr;

    bool irIzquierda = (calificacion < nodo->dato.getCalificacion()) ||
                       (calificacion == nodo->dato.getCalificacion() && id < nodo->dato.getId());
    bool esElNodo = (calificacion == nodo->dato.getCalificacion() && id == nodo->dato.getId());

    if (irIzquierda) {
        nodo->izquierdo = eliminarRec(nodo->izquierdo, calificacion, id, eliminado);
    } else if (!esElNodo) {
        nodo->derecho = eliminarRec(nodo->derecho, calificacion, id, eliminado);
    } else {
        eliminado = true;
        if (!nodo->izquierdo && !nodo->derecho) {
            delete nodo;
            return nullptr;
        }
        if (!nodo->izquierdo) {
            NodoEncuesta* temp = nodo->derecho;
            delete nodo;
            return temp;
        }
        if (!nodo->derecho) {
            NodoEncuesta* temp = nodo->izquierdo;
            delete nodo;
            return temp;
        }
        NodoEncuesta* sucesor = encontrarMinNodo(nodo->derecho);
        nodo->dato = sucesor->dato;
        bool dummy = false;
        nodo->derecho = eliminarRec(nodo->derecho, sucesor->dato.getCalificacion(), sucesor->dato.getId(), dummy);
    }
    return nodo;
}

int ArbolEncuestas::getCantidad() const {
    return cantidad;
}