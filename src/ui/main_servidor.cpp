#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include <httplib.h>
#include <nlohmann/json.hpp>

#include "../../include/service/ArbolEncuestas.h"
#include "../../include/service/GeneradorEncuestas.h"
#include "../../include/service/ServicioOperaciones.h"

using json = nlohmann::json;

namespace {

void responder(httplib::Response &res, int estado, const json &cuerpo) {
    res.status = estado;
    res.set_content(cuerpo.dump(), "application/json; charset=utf-8");
}

json leerCuerpo(const httplib::Request &req) {
    if (req.body.empty()) {
        return json::object();
    }
    return json::parse(req.body);
}

std::string variableEntorno(const std::string &nombre, const std::string &defecto) {
    const char *valor = std::getenv(nombre.c_str());
    if (valor == nullptr || std::string(valor).empty()) {
        return defecto;
    }
    return valor;
}

json encuestaAJson(const Encuesta &e) {
    return {
        {"id", e.getId()},
        {"telefonoUsuario", e.getTelefonoUsuario()},
        {"departamento", e.getDepartamento()},
        {"calificacion", e.getCalificacion()},
        {"comentario", e.getComentario()}
    };
}

} // namespace

int main() {
    ServicioOperaciones servicio;
    const std::string archivoUnidades =
        variableEntorno("UNIDADES_FILE", "config/unidades.json");
    servicio.cargarUnidades(archivoUnidades);

    // El mapa vial es obligatorio: sin él no se pueden asignar unidades y no hay
    // respaldo por distancia euclidiana. Es un error de configuración: se avisa y
    // el servidor no arranca (cargarMapa explica el motivo por stderr).
    const std::string archivoMapa = variableEntorno("MAPA_FILE", "config/mapa.json");
    if (!servicio.cargarMapa(archivoMapa)) {
        std::cerr << "ERROR DE CONFIGURACION: no se pudo cargar el mapa vial (" << archivoMapa
                  << "). Revisa MAPA_FILE y el contenido del archivo." << std::endl;
        return 1;
    }
    std::cout << "Mapa vial cargado desde " << archivoMapa << std::endl;

    // ==================== INICIALIZACION ABB ENCUESTAS ====================
    ArbolEncuestas arbolEncuestas;
    GeneradorEncuestas generadorEncuestas;
    generadorEncuestas.generarLote(arbolEncuestas, 20);

    int puerto = 9000;
    try {
        puerto = std::stoi(variableEntorno("CPP_API_PORT", "9000"));
    } catch (const std::exception &) {
        puerto = 9000;
    }

    httplib::Server servidor;
    servidor.set_post_routing_handler([](const httplib::Request &, httplib::Response &res) {
        res.set_header("Access-Control-Allow-Origin", "*");
        res.set_header("Access-Control-Allow-Methods", "GET, POST, PATCH, DELETE, OPTIONS");
        res.set_header("Access-Control-Allow-Headers", "Content-Type");
    });

    servidor.Options(R"(/.*)", [](const httplib::Request &, httplib::Response &res) {
        res.status = 204;
    });

    servidor.Get("/api/salud", [](const httplib::Request &, httplib::Response &res) {
        responder(res, 200, {{"estado", "ok"}, {"servicio", "core-cpp"}});
    });

    servidor.Get("/api/mapa", [&servicio](const httplib::Request &, httplib::Response &res) {
        try {
            responder(res, 200, servicio.obtenerMapa());
        } catch (const std::exception &excepcion) {
            responder(res, 500, {{"detail", excepcion.what()}});
        }
    });

    servidor.Get("/api/colas", [&servicio](const httplib::Request &, httplib::Response &res) {
        try {
            responder(res, 200, {{"emergencias", servicio.listarEmergencias("", "")}});
        } catch (const std::exception &excepcion) {
            responder(res, 500, {{"detail", excepcion.what()}});
        }
    });

    servidor.Get("/api/emergencias",
                 [&servicio](const httplib::Request &req, httplib::Response &res) {
                     try {
                         responder(res, 200,
                                   {{"emergencias",
                                     servicio.listarEmergencias(
                                         req.get_param_value("estado"),
                                         req.get_param_value("departamento"))}});
                     } catch (const std::exception &excepcion) {
                         responder(res, 500, {{"detail", excepcion.what()}});
                     }
                 });

    servidor.Post("/api/emergencias",
                  [&servicio](const httplib::Request &req, httplib::Response &res) {
                      try {
                          const json datos = leerCuerpo(req);
                          responder(res, 200, servicio.crearEmergencia(datos));
                      } catch (const ErrorOperacion &error) {
                          responder(res, error.getCodigo(), {{"detail", error.what()}});
                      } catch (const json::exception &excepcion) {
                          responder(res, 400,
                                    {{"detail",
                                      std::string("JSON inválido: ") + excepcion.what()}});
                      } catch (const std::exception &excepcion) {
                          responder(res, 500, {{"detail", excepcion.what()}});
                      }
                  });

    servidor.Get(R"(/api/emergencias/([^/]+))",
                 [&servicio](const httplib::Request &req, httplib::Response &res) {
                     try {
                         responder(res, 200,
                                   servicio.obtenerEmergencia(req.matches[1].str()));
                     } catch (const ErrorOperacion &error) {
                         responder(res, error.getCodigo(), {{"detail", error.what()}});
                     } catch (const std::exception &excepcion) {
                         responder(res, 500, {{"detail", excepcion.what()}});
                     }
                 });

    auto atender = [&servicio](const httplib::Request &req, httplib::Response &res) {
        try {
            const json datos = leerCuerpo(req);
            if (!datos.is_object() || !datos.contains("departamento") ||
                !datos["departamento"].is_string()) {
                responder(res, 422, {{"detail", "Falta el departamento."}});
                return;
            }
            const bool atendida = datos.value("atendida", true);
            responder(res, 200,
                      servicio.atender(req.matches[1].str(),
                                       datos["departamento"].get<std::string>(),
                                       atendida));
        } catch (const ErrorOperacion &error) {
            responder(res, error.getCodigo(), {{"detail", error.what()}});
        } catch (const json::exception &excepcion) {
            responder(res, 400,
                      {{"detail", std::string("JSON inválido: ") + excepcion.what()}});
        } catch (const std::exception &excepcion) {
            responder(res, 500, {{"detail", excepcion.what()}});
        }
    };

    servidor.Post(R"(/api/emergencias/([^/]+)/atender)", atender);
    servidor.Patch(R"(/api/emergencias/([^/]+))", atender);

    servidor.Get("/api/unidades",
                 [&servicio](const httplib::Request &, httplib::Response &res) {
                     try {
                         responder(res, 200, {{"unidades", servicio.listarUnidades()}});
                     } catch (const std::exception &excepcion) {
                         responder(res, 500, {{"detail", excepcion.what()}});
                     }
                 });

    servidor.Post("/api/unidades",
                  [&servicio](const httplib::Request &req, httplib::Response &res) {
                      try {
                          const json datos = leerCuerpo(req);
                          if (!datos.is_object()) {
                              responder(res, 422, {{"detail", "Datos de unidad inválidos."}});
                              return;
                          }
                          const std::string id = datos.value("id", "");
                          const std::string departamento =
                              datos.value("departamento", "");
                          const int x = datos.value("x", 0);
                          const int y = datos.value("y", 0);
                          const double efectividad = datos.value("efectividad", 1.0);
                          const double velocidad = datos.value("velocidad", 30.0);
                          responder(res, 200,
                                    servicio.registrarUnidad(
                                        departamento, id, x, y, efectividad, velocidad));
                      } catch (const ErrorOperacion &error) {
                          responder(res, error.getCodigo(), {{"detail", error.what()}});
                      } catch (const json::exception &excepcion) {
                          responder(res, 400,
                                    {{"detail",
                                      std::string("JSON inválido: ") + excepcion.what()}});
                      } catch (const std::exception &excepcion) {
                          responder(res, 500, {{"detail", excepcion.what()}});
                      }
                  });

    servidor.Post(R"(/api/unidades/([^/]+)/liberar)",
                  [&servicio](const httplib::Request &req, httplib::Response &res) {
                      try {
                          const std::string id = req.matches[1].str();
                          if (!servicio.liberarUnidad(id)) {
                              responder(res, 404, {{"detail", "Unidad no encontrada."}});
                              return;
                          }
                          responder(res, 200,
                                    {{"estado", "liberada"}, {"unidad", id}});
                      } catch (const std::exception &excepcion) {
                          responder(res, 500, {{"detail", excepcion.what()}});
                      }
                  });

    servidor.Post("/api/operaciones/reiniciar",
                  [&servicio](const httplib::Request &, httplib::Response &res) {
                      try {
                          servicio.reiniciar();
                          responder(res, 200, {{"estado", "reiniciado"}});
                      } catch (const std::exception &excepcion) {
                          responder(res, 500, {{"detail", excepcion.what()}});
                      }
                  });

    // ==================== MODULO ENCUESTAS DE SATISFACCION (ABB) ====================
    // GET /api/encuestas -> Histograma + Minimo/Maximo + Lista ordenada in-order
    servidor.Get("/api/encuestas", [&arbolEncuestas](const httplib::Request &, httplib::Response &res) {
        try {
            const std::vector<Encuesta> ordenadas = arbolEncuestas.obtenerOrdenadas();
            int conteo[6] = {0, 0, 0, 0, 0, 0};
            json lista = json::array();

            for (const auto &e : ordenadas) {
                int cal = e.getCalificacion();
                if (cal >= 1 && cal <= 5) {
                    conteo[cal]++;
                }
                lista.push_back(encuestaAJson(e));
            }

            json histJson = {
                {"1", conteo[1]},
                {"2", conteo[2]},
                {"3", conteo[3]},
                {"4", conteo[4]},
                {"5", conteo[5]}
            };

            json minJson = nullptr;
            if (const Encuesta *minEnc = arbolEncuestas.obtenerMinimo()) {
                minJson = encuestaAJson(*minEnc);
            }

            json maxJson = nullptr;
            if (const Encuesta *maxEnc = arbolEncuestas.obtenerMaximo()) {
                maxJson = encuestaAJson(*maxEnc);
            }

            responder(res, 200, {
                {"total", arbolEncuestas.getCantidad()},
                {"histograma", histJson},
                {"minimo", minJson},
                {"maximo", maxJson},
                {"encuestas", lista}
            });
        } catch (const std::exception &excepcion) {
            responder(res, 500, {{"detail", excepcion.what()}});
        }
    });

    // GET /api/encuestas/rango?min=1&max=2 -> Busqueda por rango O(h + k)
    servidor.Get("/api/encuestas/rango", [&arbolEncuestas](const httplib::Request &req, httplib::Response &res) {
        try {
            int minCal = req.has_param("min") ? std::stoi(req.get_param_value("min")) : 1;
            int maxCal = req.has_param("max") ? std::stoi(req.get_param_value("max")) : 5;
            if (minCal > maxCal) std::swap(minCal, maxCal);

            json resultados = json::array();
            for (const auto &e : arbolEncuestas.buscarPorRango(minCal, maxCal)) {
                resultados.push_back(encuestaAJson(e));
            }
            responder(res, 200, {
                {"min", minCal},
                {"max", maxCal},
                {"total", resultados.size()},
                {"encuestas", resultados}
            });
        } catch (const std::exception &excepcion) {
            responder(res, 400, {{"detail", excepcion.what()}});
        }
    });

    // POST /api/encuestas -> Insertar nueva encuesta O(h)
    servidor.Post("/api/encuestas", [&arbolEncuestas](const httplib::Request &req, httplib::Response &res) {
        try {
            const json datos = leerCuerpo(req);
            std::string id = datos.value("id", "ENC-" + std::to_string(1000 + arbolEncuestas.getCantidad() + 1));
            std::string telefono = datos.value("telefonoUsuario", "3000000000");
            std::string departamento = datos.value("departamento", "bomberos");
            int calificacion = std::clamp(datos.value("calificacion", 5), 1, 5);
            std::string comentario = datos.value("comentario", "Sin comentario adicional.");

            Encuesta nueva(id, telefono, departamento, calificacion, comentario);
            arbolEncuestas.insertar(nueva);
            responder(res, 200, {{"estado", "creada"}, {"encuesta", encuestaAJson(nueva)}});
        } catch (const std::exception &excepcion) {
            responder(res, 400, {{"detail", excepcion.what()}});
        }
    });

    // POST /api/encuestas/regenerar -> Limpiar ABB y poblar con N encuestas aleatorias
    servidor.Post("/api/encuestas/regenerar",
                  [&arbolEncuestas, &generadorEncuestas](const httplib::Request &req, httplib::Response &res) {
                      try {
                          const json datos = leerCuerpo(req);
                          int cantidad = std::clamp(datos.value("cantidad", 25), 5, 200);
                          for (const auto &e : arbolEncuestas.obtenerOrdenadas()) {
                              arbolEncuestas.eliminar(e.getCalificacion(), e.getId());
                          }
                          generadorEncuestas.generarLote(arbolEncuestas, cantidad);
                          responder(res, 200, {{"estado", "regenerado"}, {"total", arbolEncuestas.getCantidad()}});
                      } catch (const std::exception &excepcion) {
                          responder(res, 500, {{"detail", excepcion.what()}});
                      }
                  });

    // DELETE /api/encuestas/:id -> Eliminar nodo del ABB O(h)
    servidor.Delete(R"(/api/encuestas/([^/]+))", [&arbolEncuestas](const httplib::Request &req, httplib::Response &res) {
        try {
            const std::string id = req.matches[1].str();
            bool eliminado = false;
            if (req.has_param("calificacion")) {
                int cal = std::stoi(req.get_param_value("calificacion"));
                eliminado = arbolEncuestas.eliminar(cal, id);
            } else {
                for (const auto &e : arbolEncuestas.obtenerOrdenadas()) {
                    if (e.getId() == id) {
                        eliminado = arbolEncuestas.eliminar(e.getCalificacion(), id);
                        break;
                    }
                }
            }
            if (!eliminado) {
                responder(res, 404, {{"detail", "Encuesta no encontrada en el ABB."}});
                return;
            }
            responder(res, 200, {{"estado", "eliminada"}, {"id", id}});
        } catch (const std::exception &excepcion) {
            responder(res, 500, {{"detail", excepcion.what()}});
        }
    });

    std::cout << "Core C++ escuchando en 0.0.0.0:" << puerto
              << " (unidades: " << archivoUnidades << ")\n";
    if (!servidor.listen("0.0.0.0", puerto)) {
        std::cerr << "No se pudo iniciar el servidor C++ en el puerto " << puerto << "\n";
        return 1;
    }
    return 0;
}