#ifndef GENERADOR_ENCUESTAS_H
#define GENERADOR_ENCUESTAS_H

#include "service/ArbolEncuestas.h"
#include <random>

class GeneradorEncuestas {
private:
    std::mt19937 gen;
    int contadorId;

public:
    GeneradorEncuestas();
    void generarLote(ArbolEncuestas& arbol, int cantidad);
    static void mostrarGraficoBarras(const ArbolEncuestas& arbol);
};

#endif