#include <iostream>
#include "service/ArbolEncuestas.h"
#include "service/GeneradorEncuestas.h"

int main() {
    ArbolEncuestas arbol;
    GeneradorEncuestas generador;

    generador.generarLote(arbol, 20);
    GeneradorEncuestas::mostrarGraficoBarras(arbol);

    const Encuesta* peor = arbol.obtenerMinimo();
    if (peor) {
        std::cout << "\n[MINIMO] Peor calificacion: " << peor->getCalificacion()
                  << " estrellas | ID: " << peor->getId()
                  << " | Depto: " << peor->getDepartamento()
                  << " | Comentario: " << peor->getComentario() << "\n";
    }

    const Encuesta* mejor = arbol.obtenerMaximo();
    if (mejor) {
        std::cout << "[MAXIMO] Mejor calificacion: " << mejor->getCalificacion()
                  << " estrellas | ID: " << mejor->getId()
                  << " | Depto: " << mejor->getDepartamento() << "\n";
    }

    auto criticas = arbol.buscarPorRango(1, 2);
    std::cout << "\n[RANGO 1 a 2] Encuestas criticas encontradas: " << criticas.size() << "\n";
    for (const auto& e : criticas) {
        std::cout << "  - " << e.getId() << " (" << e.getCalificacion() << "*): " << e.getComentario() << "\n";
    }

    if (peor) {
        std::string idBorrar = peor->getId();
        int calBorrar = peor->getCalificacion();
        if (arbol.eliminar(calBorrar, idBorrar)) {
            std::cout << "\n[ELIMINAR] Se elimino la encuesta " << idBorrar
                      << ". Total actual en arbol: " << arbol.getCantidad() << "\n";
        }
    }

    return 0;
}