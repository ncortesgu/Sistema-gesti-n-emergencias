#include "service/GeneradorEncuestas.h"
#include <iostream>
#include <vector>

GeneradorEncuestas::GeneradorEncuestas()
    : gen(std::random_device{}()), contadorId(1000) {}

void GeneradorEncuestas::generarLote(ArbolEncuestas& arbol, int cantidad) {
    std::discrete_distribution<> distCalificacion({5, 5, 10, 35, 45});
    std::uniform_int_distribution<> distDepto(0, 3);

    const std::vector<std::string> deptos = {"ambulancia", "bomberos", "policia", "defensa_civil"};
    const std::vector<std::string> comentarios = {
        "Tiempo de respuesta muy lento.",
        "La unidad tardo bastante en llegar.",
        "Atencion aceptable, pero puede mejorar.",
        "Buen servicio, personal atento.",
        "Excelente atencion, llegaron muy rapido."
    };

    for (int i = 0; i < cantidad; ++i) {
        int nota = distCalificacion(gen) + 1;
        std::string id = "ENC-" + std::to_string(++contadorId);
        std::string tel = "300" + std::to_string(1000000 + (contadorId * 37) % 8999999);
        std::string depto = deptos[distDepto(gen)];

        Encuesta e(id, tel, depto, nota, comentarios[nota - 1]);
        arbol.insertar(e);
    }
}

void GeneradorEncuestas::mostrarGraficoBarras(const ArbolEncuestas& arbol) {
    std::vector<Encuesta> todas = arbol.obtenerOrdenadas();
    int conteo[6] = {0};

    for (const auto& e : todas) {
        if (e.getCalificacion() >= 1 && e.getCalificacion() <= 5) {
            conteo[e.getCalificacion()]++;
        }
    }

    std::cout << "\n=== DISTRIBUCION DE SATISFACCION (Total: " << arbol.getCantidad() << ") ===\n";
    for (int estrella = 5; estrella >= 1; --estrella) {
        std::cout << estrella << " estrellas | ";
        for (int b = 0; b < conteo[estrella]; ++b) {
            std::cout << "#";
        }
        std::cout << " (" << conteo[estrella] << ")\n";
    }
    std::cout << "====================================================\n";
}