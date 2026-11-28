#ifndef GRAFO_VIAL_H
#define GRAFO_VIAL_H

#include <functional>
#include <string>
#include <vector>

#include "model/Ruta.h"
#include "model/coordenadas.h"

// Radio máximo, en km, para "enganchar" un punto (unidad o emergencia) a un nodo de
// la red. Se mide con Haversine sobre lat/lng reales. Más allá de este radio el
// punto se considera fuera de la red vial: no hay ruta válida para él.
constexpr double RADIO_ENGANCHE_KM = 0.150;

// Intersección (o instalación) de la red vial.
struct NodoVial {
    int id;
    std::string nombre;
    double lat;
    double lng;
    int x; // posición en la cuadrícula 0-1000 que usa el motor
    int y;
};

// Tramo dirigido hacia otro nodo: es lo que recorre Dijkstra.
// Una calle de doble sentido genera dos tramos, uno en cada nodo.
struct AristaVial {
    int destino;
    double km;
    double velMaxKmH; // límite de velocidad del tramo; 0 = sin límite
    // Puntos intermedios del trazado (calles con curvas), ordenados desde el
    // nodo dueño de esta lista hacia `destino`. No incluye los dos extremos.
    std::vector<PuntoRuta> geometria;
};

// Datos opcionales de una calle al agregarla.
struct OpcionesCalle {
    // Longitud en km. Si no es positiva, se calcula con la longitud del trazado
    // completo (a -> puntos intermedios -> b).
    double km = -1.0;
    // Puntos intermedios del trazado, de `a` hacia `b`.
    std::vector<PuntoRuta> geometria;
    // false = sentido único, solo de `a` hacia `b`.
    bool dobleSentido = true;
    // Límite de velocidad de la calle en km/h; 0 = sin límite.
    double velMaxKmH = 0.0;
};

// Calle tal como se definió (una sola entrada por calle, sin importar su sentido).
struct CalleVial {
    int a;
    int b;
    double km;
    std::vector<PuntoRuta> geometria;
    bool dobleSentido;
    double velMaxKmH;
};

// Costo de recorrer un tramo. Debe devolver un número finito y no negativo
// (Dijkstra no es correcto con costos negativos).
using FuncionCosto = std::function<double(const AristaVial &)>;

// Resultado de Dijkstra desde un nodo origen hacia todos los demás.
struct ResultadoDijkstra {
    int origen = -1;
    // Costo mínimo acumulado hasta cada nodo, en la unidad de la función de costo
    // usada (km por defecto, minutos con costoTiempoMin). Infinito si no es alcanzable.
    std::vector<double> costo;
    std::vector<int> previo;       // nodo anterior en el camino; -1 si no hay
    std::vector<int> aristaPrevia; // posición, dentro de la lista de tramos del nodo
                                   // anterior, del tramo usado para llegar; -1 si no hay

    bool alcanzable(int nodo) const;
};

// Grafo dirigido y ponderado de la red vial, como lista de adyacencia.
// Una calle de doble sentido son dos tramos; una de sentido único, uno.
class GrafoVial {
private:
    std::vector<NodoVial> nodos;
    std::vector<std::vector<AristaVial>> adyacencia;
    std::vector<CalleVial> calles;

    // Kilómetros que representa una unidad de la cuadrícula 0-1000 en cada eje.
    // Sirve para que "el nodo más cercano" se mida en distancia real aunque la
    // zona no sea cuadrada. Por defecto 1 y 1 (cuadrícula sin escala).
    double kmPorUnidadX = 1.0;
    double kmPorUnidadY = 1.0;

    // Zona geográfica que representa la cuadrícula 0-1000: x crece hacia el este
    // (oeste -> este) e y crece hacia el sur (norte -> sur). Permite pasar un punto
    // de la cuadrícula a lat/lng y medir su distancia con Haversine.
    double zonaNorte = 0.0;
    double zonaSur = 0.0;
    double zonaOeste = 0.0;
    double zonaEste = 0.0;
    bool zonaDefinida = false;

    void validarNodo(int id) const;

public:
    // Agrega una intersección y devuelve su id (0, 1, 2, ...).
    // Lanza std::invalid_argument si lat/lng no son finitos o están fuera de rango,
    // o si x/y no están en la cuadrícula 0-1000.
    int agregarNodo(const std::string &nombre, double lat, double lng, int x, int y);

    // Agrega una calle de doble sentido entre dos nodos. Si `km` no es positivo,
    // se calcula con la distancia entre sus coordenadas.
    void agregarArista(int a, int b, double km = -1.0);

    // Agrega una calle con todas sus opciones (sentido, trazado, límite de velocidad).
    // Lanza std::out_of_range si un nodo no existe y std::invalid_argument si algún
    // valor no es válido (NaN, infinito, negativo, puntos fuera de rango, a == b).
    void agregarArista(int a, int b, const OpcionesCalle &opciones);

    // Define cuántos km equivale una unidad de la cuadrícula en cada eje.
    void definirEscalaCuadricula(double kmPorUnidadX, double kmPorUnidadY);

    // Define la zona geográfica de la cuadrícula 0-1000. Lanza std::invalid_argument
    // si algún valor no es finito, está fuera de rango o la zona no tiene área
    // (norte > sur y este > oeste).
    void definirZona(double norte, double sur, double oeste, double este);
    bool tieneZona() const;

    // Pasa un punto de la cuadrícula 0-1000 a lat/lng (inverso de la fórmula con la
    // que se calcula x,y de cada nodo). Lanza std::logic_error si no hay zona.
    PuntoRuta puntoGeografico(const coordenadas &ubicacion) const;

    bool vacio() const;
    int cantidadNodos() const;
    int cantidadAristas() const; // número de calles (no de tramos)
    const NodoVial &obtenerNodo(int id) const;
    const std::vector<AristaVial> &vecinos(int id) const;
    const std::vector<CalleVial> &todasLasCalles() const;

    // Nodo más cercano a unas coordenadas de la cuadrícula 0-1000 (medido con la
    // escala definida); -1 si el grafo está vacío.
    int nodoMasCercano(const coordenadas &ubicacion) const;

    // Nodo más cercano medido con Haversine sobre lat/lng (el punto de la cuadrícula
    // se convierte con la zona). Devuelve -1 si el grafo está vacío o si el nodo más
    // cercano queda a más de `radioMaxKm`: el punto está fuera de la red vial.
    // Lanza std::logic_error si no hay zona y std::invalid_argument si el radio no
    // es finito y positivo.
    int nodoMasCercano(const coordenadas &ubicacion, double radioMaxKm) const;

    // Convierte lat/lng a la cuadrícula interna 0-1000 usando la zona del mapa.
    // Lanza std::logic_error si no hay zona definida.
    coordenadas aCuadricula(double lat, double lng) const;

    // Camino de menor costo desde `origen` hacia todos los nodos, siguiendo el
    // sentido de las calles. O((V + E) log V). Lanza std::invalid_argument si la
    // función de costo devuelve un valor negativo o no finito.
    ResultadoDijkstra dijkstra(int origen, const FuncionCosto &costo = costoKm) const;

    // Reconstruye el camino origen -> hasta a partir de un resultado de Dijkstra,
    // con el trazado completo (incluye los puntos intermedios de cada calle) y la
    // longitud real en km. Devuelve una ruta vacía (valida() == false) si `hasta`
    // no es alcanzable. Lanza std::invalid_argument si `resultado` no fue producido
    // por este grafo (tamaños distintos, índices inválidos o ciclos).
    Ruta construirRuta(const ResultadoDijkstra &resultado, int hasta) const;

    // Costo por longitud: minimiza los km recorridos.
    static double costoKm(const AristaVial &tramo);

    // Costo por tiempo en minutos para una unidad que va a `velocidadKmH`, sin
    // superar el límite de velocidad de cada calle. Lanza std::invalid_argument si
    // la velocidad no es finita y positiva.
    static FuncionCosto costoTiempoMin(double velocidadKmH);

    // Distancia sobre la superficie terrestre entre dos puntos lat/lng, en km.
    // Lanza std::invalid_argument si algún valor no es finito.
    static double distanciaHaversineKm(double lat1, double lng1, double lat2, double lng2);
};

#endif // GRAFO_VIAL_H
