#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <mutex>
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

int variableEntera(const std::string &nombre, int defecto) {
    try {
        return std::stoi(variableEntorno(nombre, std::to_string(defecto)));
    } catch (const std::exception &) {
        return defecto;
    }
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

void cargarEncuestasDesdeBD(ServicioOperaciones &servicio, ArbolEncuestas &arbol) {
    const json guardadas = servicio.listarEncuestas();
    for (const json &item : guardadas) {
        if (!item.is_object()) continue;
        const std::string id = item.value("id", "");
        if (id.empty()) continue;
        Encuesta encuesta(
            id,
            item.value("telefonoUsuario", "3000000000"),
            item.value("departamento", "bomberos"),
            std::clamp(item.value("calificacion", 5), 1, 5),
            item.value("comentario", "Sin comentario adicional."));
        arbol.insertar(encuesta);
    }
}

} // namespace

int main() {
    ServicioOperaciones servicio;

    // El mapa se carga primero: las unidades y emergencias usan su bbox para
    // convertir lat/lng a la cuadrícula interna 0-1000.
    const std::string archivoMapa = variableEntorno("MAPA_FILE", "config/mapa.json");
    if (!servicio.cargarMapa(archivoMapa)) {
        std::cerr << "ERROR DE CONFIGURACION: no se pudo cargar el mapa vial (" << archivoMapa
                  << "). Revisa MAPA_FILE y el contenido del archivo." << std::endl;
        return 1;
    }

    const std::string archivoUnidades =
        variableEntorno("UNIDADES_FILE", "config/unidades.json");
    servicio.cargarUnidades(archivoUnidades);

    servicio.configurarAuditoria(variableEntorno("DATABASE_URL", ""));
    const json estadoBD = servicio.cargarEstadoDesdeBD();
    const bool habiaEstado = estadoBD.value("cargado", false);
    if (habiaEstado) {
        std::cout << "Estado rehidratado desde PostgreSQL: "
                  << estadoBD.value("emergencias", 0) << " emergencias, "
                  << estadoBD.value("unidades", 0) << " unidades.\n";
    }

    // Primera ejecución: flota y emergencias al azar dentro de las zonas de la ciudad.
    if (!habiaEstado && variableEntorno("SIMULACION_INICIAL", "1") != "0") {
        const json inicial = servicio.inicializarOperacion(
            variableEntera("UNIDADES_POR_DEPARTAMENTO", 3),
            variableEntera("EMERGENCIAS_INICIALES", 10));
        std::cout << "Operación inicializada: " << inicial["unidades"].size()
                  << " unidades y " << inicial.value("generadas", 0)
                  << " emergencias.\n";
    }

    // ==================== MODULO ENCUESTAS DE SATISFACCION (ABB) ====================
    ArbolEncuestas arbolEncuestas;
    GeneradorEncuestas generadorEncuestas;
    std::mutex encuestasMutex;
    cargarEncuestasDesdeBD(servicio, arbolEncuestas);
    if (arbolEncuestas.getCantidad() == 0) {
        generadorEncuestas.generarLote(arbolEncuestas, 20);
        for (const Encuesta &encuesta : arbolEncuestas.obtenerOrdenadas()) {
            servicio.guardarEncuesta(encuestaAJson(encuesta));
        }
    }
    std::cout << "Encuestas cargadas: " << arbolEncuestas.getCantidad() << ".\n";

    // Auto-despacho y auto-resolución: cada segundo avanza el reloj de las
    // atenciones y asigna unidades libres a las emergencias pendientes.
    if (variableEntorno("AUTODESPACHO", "1") != "0") {
        double minutosPorSegundo = 1.0;
        try {
            minutosPorSegundo = std::stod(variableEntorno("MINUTOS_POR_SEGUNDO", "1"));
        } catch (const std::exception &) {
            minutosPorSegundo = 1.0;
        }
        servicio.iniciarAutomatizacion(minutosPorSegundo);
        std::cout << "Auto-despacho activo (" << minutosPorSegundo
                  << " min simulados por segundo).\n";
    }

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

    servidor.Get("/api/salud", [&servicio](const httplib::Request &, httplib::Response &res) {
        try {
            const json simulacion = servicio.estadoSimulacion();
            responder(res, 200,
                      {{"estado", "ok"},
                       {"servicio", "core-cpp"},
                       {"mapa", true},
                       {"auditoria", servicio.estadoAuditoria()},
                       {"simulacion", simulacion},
                       {"automatizacion", servicio.estadoAutomatizacion()}});
        } catch (const std::exception &excepcion) {
            responder(res, 500, {{"detail", excepcion.what()}});
        }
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
                          const double lat = datos.value("lat", -1.0);
                          const double lng = datos.value("lng", -1.0);
                          responder(res, 200,
                                    servicio.registrarUnidad(
                                        departamento, id, x, y, efectividad,
                                        velocidad, lat, lng));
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

    servidor.Post("/api/operaciones/inicializar",
                  [&servicio](const httplib::Request &req, httplib::Response &res) {
                      try {
                          const json datos = leerCuerpo(req);
                          const int unidades =
                              std::clamp(datos.value("unidades_por_departamento", 3), 1, 10);
                          const int emergencias =
                              std::clamp(datos.value("emergencias_iniciales", 10), 0, 200);
                          responder(res, 200,
                                    servicio.inicializarOperacion(unidades, emergencias));
                      } catch (const ErrorOperacion &error) {
                          responder(res, error.getCodigo(), {{"detail", error.what()}});
                      } catch (const std::exception &excepcion) {
                          responder(res, 500, {{"detail", excepcion.what()}});
                      }
                  });

    servidor.Post("/api/flota/regenerar",
                  [&servicio](const httplib::Request &req, httplib::Response &res) {
                      try {
                          const json datos = leerCuerpo(req);
                          const int cantidad =
                              std::clamp(datos.value("por_departamento", 3), 1, 10);
                          const bool persistir = datos.value("persistir", true);
                          responder(res, 200,
                                    servicio.regenerarFlota(cantidad, persistir));
                      } catch (const ErrorOperacion &error) {
                          responder(res, error.getCodigo(), {{"detail", error.what()}});
                      } catch (const std::exception &excepcion) {
                          responder(res, 500, {{"detail", excepcion.what()}});
                      }
                  });

    servidor.Post("/api/simulacion/paso",
                  [&servicio](const httplib::Request &req, httplib::Response &res) {
                      try {
                          const json datos = leerCuerpo(req);
                          const int cantidad = std::clamp(datos.value("cantidad", 1), 1, 100);
                          const std::string zona = datos.value("zona", "");
                          responder(res, 200,
                                    servicio.generarEmergencias(cantidad, zona));
                      } catch (const ErrorOperacion &error) {
                          responder(res, error.getCodigo(), {{"detail", error.what()}});
                      } catch (const std::exception &excepcion) {
                          responder(res, 500, {{"detail", excepcion.what()}});
                      }
                  });

    servidor.Post("/api/simulacion/iniciar",
                  [&servicio](const httplib::Request &req, httplib::Response &res) {
                      try {
                          const json datos = leerCuerpo(req);
                          const int intervalo =
                              std::clamp(datos.value("intervalo_seg", 15), 5, 3600);
                          responder(res, 200, servicio.iniciarSimulacion(intervalo));
                      } catch (const std::exception &excepcion) {
                          responder(res, 500, {{"detail", excepcion.what()}});
                      }
                  });

    servidor.Post("/api/simulacion/detener",
                  [&servicio](const httplib::Request &, httplib::Response &res) {
                      try {
                          responder(res, 200, servicio.detenerSimulacion());
                      } catch (const std::exception &excepcion) {
                          responder(res, 500, {{"detail", excepcion.what()}});
                      }
                  });

    servidor.Get("/api/simulacion/estado",
                 [&servicio](const httplib::Request &, httplib::Response &res) {
                     try {
                         responder(res, 200, servicio.estadoSimulacion());
                     } catch (const std::exception &excepcion) {
                         responder(res, 500, {{"detail", excepcion.what()}});
                     }
                 });

    servidor.Get("/api/automatizacion/estado",
                 [&servicio](const httplib::Request &, httplib::Response &res) {
                     try {
                         responder(res, 200, servicio.estadoAutomatizacion());
                     } catch (const std::exception &excepcion) {
                         responder(res, 500, {{"detail", excepcion.what()}});
                     }
                 });

    servidor.Post("/api/automatizacion/iniciar",
                  [&servicio](const httplib::Request &req, httplib::Response &res) {
                      try {
                          const json datos = leerCuerpo(req);
                          const double escala = datos.value("minutos_por_segundo", 1.0);
                          responder(res, 200, servicio.iniciarAutomatizacion(escala));
                      } catch (const std::exception &excepcion) {
                          responder(res, 500, {{"detail", excepcion.what()}});
                      }
                  });

    servidor.Post("/api/automatizacion/detener",
                  [&servicio](const httplib::Request &, httplib::Response &res) {
                      try {
                          responder(res, 200, servicio.detenerAutomatizacion());
                      } catch (const std::exception &excepcion) {
                          responder(res, 500, {{"detail", excepcion.what()}});
                      }
                  });

    servidor.Post("/api/automatizacion/paso",
                  [&servicio](const httplib::Request &req, httplib::Response &res) {
                      try {
                          const json datos = leerCuerpo(req);
                          const double minutos = datos.value("minutos", 1.0);
                          responder(res, 200, servicio.pasoAutomatizacion(minutos));
                      } catch (const std::exception &excepcion) {
                          responder(res, 500, {{"detail", excepcion.what()}});
                      }
                  });

    servidor.Get("/api/auditoria",
                 [&servicio](const httplib::Request &req, httplib::Response &res) {
                     try {
                         int limite = 50;
                         int desplazamiento = 0;
                         try {
                             if (req.has_param("limite")) {
                                 limite = std::stoi(req.get_param_value("limite"));
                             }
                             if (req.has_param("desplazamiento")) {
                                 desplazamiento =
                                     std::stoi(req.get_param_value("desplazamiento"));
                             }
                         } catch (const std::exception &) {
                         }
                         responder(res, 200,
                                   servicio.obtenerAuditoria(
                                       req.get_param_value("tipo"),
                                       req.get_param_value("entidad"),
                                       req.get_param_value("entidad_id"),
                                       req.get_param_value("q"), limite,
                                       desplazamiento));
                     } catch (const std::exception &excepcion) {
                         responder(res, 500, {{"detail", excepcion.what()}});
                     }
                 });

    servidor.Get("/api/auditoria/resumen",
                 [&servicio](const httplib::Request &, httplib::Response &res) {
                     try {
                         responder(res, 200, servicio.resumenAuditoria());
                     } catch (const std::exception &excepcion) {
                         responder(res, 500, {{"detail", excepcion.what()}});
                     }
                 });

    servidor.Get("/api/auditoria/export.csv",
                 [&servicio](const httplib::Request &req, httplib::Response &res) {
                     try {
                         const std::string csv = servicio.exportarAuditoriaCsv(
                             req.get_param_value("tipo"),
                             req.get_param_value("entidad"),
                             req.get_param_value("entidad_id"),
                             req.get_param_value("q"));
                         res.set_header("Content-Disposition",
                                        "attachment; filename=\"auditoria-sge.csv\"");
                         res.set_content(csv, "text/csv; charset=utf-8");
                     } catch (const std::exception &excepcion) {
                         responder(res, 500, {{"detail", excepcion.what()}});
                     }
                 });

    // ==================== MODULO ENCUESTAS DE SATISFACCION (ABB) ====================
    servidor.Get("/api/encuestas",
                 [&arbolEncuestas, &encuestasMutex](const httplib::Request &,
                                                    httplib::Response &res) {
                     try {
                         std::lock_guard<std::mutex> bloqueo(encuestasMutex);
                         const std::vector<Encuesta> ordenadas =
                             arbolEncuestas.obtenerOrdenadas();
                         int conteo[6] = {0, 0, 0, 0, 0, 0};
                         json lista = json::array();
                         for (const auto &e : ordenadas) {
                             int cal = e.getCalificacion();
                             if (cal >= 1 && cal <= 5) {
                                 conteo[cal]++;
                             }
                             lista.push_back(encuestaAJson(e));
                         }
                         json histJson = {{"1", conteo[1]}, {"2", conteo[2]},
                                          {"3", conteo[3]}, {"4", conteo[4]},
                                          {"5", conteo[5]}};
                         json minJson = nullptr;
                         if (const Encuesta *minEnc = arbolEncuestas.obtenerMinimo()) {
                             minJson = encuestaAJson(*minEnc);
                         }
                         json maxJson = nullptr;
                         if (const Encuesta *maxEnc = arbolEncuestas.obtenerMaximo()) {
                             maxJson = encuestaAJson(*maxEnc);
                         }
                         responder(res, 200,
                                   {{"total", arbolEncuestas.getCantidad()},
                                    {"histograma", histJson},
                                    {"minimo", minJson},
                                    {"maximo", maxJson},
                                    {"encuestas", lista}});
                     } catch (const std::exception &excepcion) {
                         responder(res, 500, {{"detail", excepcion.what()}});
                     }
                 });

    servidor.Get("/api/encuestas/rango",
                 [&arbolEncuestas, &encuestasMutex](const httplib::Request &req,
                                                    httplib::Response &res) {
                     try {
                         int minCal =
                             req.has_param("min") ? std::stoi(req.get_param_value("min")) : 1;
                         int maxCal =
                             req.has_param("max") ? std::stoi(req.get_param_value("max")) : 5;
                         if (minCal > maxCal) std::swap(minCal, maxCal);
                         json resultados = json::array();
                         {
                             std::lock_guard<std::mutex> bloqueo(encuestasMutex);
                             for (const auto &e :
                                  arbolEncuestas.buscarPorRango(minCal, maxCal)) {
                                 resultados.push_back(encuestaAJson(e));
                             }
                         }
                         responder(res, 200,
                                   {{"min", minCal},
                                    {"max", maxCal},
                                    {"total", resultados.size()},
                                    {"encuestas", resultados}});
                     } catch (const std::exception &excepcion) {
                         responder(res, 400, {{"detail", excepcion.what()}});
                     }
                 });

    servidor.Post("/api/encuestas",
                  [&arbolEncuestas, &encuestasMutex,
                   &servicio](const httplib::Request &req, httplib::Response &res) {
                      try {
                          const json datos = leerCuerpo(req);
                          std::string id = datos.value(
                              "id",
                              "ENC-" + std::to_string(1000 + arbolEncuestas.getCantidad() + 1));
                          std::string telefono = datos.value("telefonoUsuario", "3000000000");
                          std::string departamento = datos.value("departamento", "bomberos");
                          int calificacion = std::clamp(datos.value("calificacion", 5), 1, 5);
                          std::string comentario =
                              datos.value("comentario", "Sin comentario adicional.");
                          Encuesta nueva(id, telefono, departamento, calificacion, comentario);
                          {
                              std::lock_guard<std::mutex> bloqueo(encuestasMutex);
                              arbolEncuestas.insertar(nueva);
                          }
                          servicio.guardarEncuesta(encuestaAJson(nueva));
                          responder(res, 200,
                                    {{"estado", "creada"},
                                     {"encuesta", encuestaAJson(nueva)}});
                      } catch (const std::exception &excepcion) {
                          responder(res, 400, {{"detail", excepcion.what()}});
                      }
                  });

    servidor.Post("/api/encuestas/regenerar",
                  [&arbolEncuestas, &generadorEncuestas, &encuestasMutex,
                   &servicio](const httplib::Request &req, httplib::Response &res) {
                      try {
                          const json datos = leerCuerpo(req);
                          int cantidad = std::clamp(datos.value("cantidad", 25), 5, 200);
                          {
                              std::lock_guard<std::mutex> bloqueo(encuestasMutex);
                              for (const auto &e : arbolEncuestas.obtenerOrdenadas()) {
                                  servicio.eliminarEncuesta(e.getId());
                                  arbolEncuestas.eliminar(e.getCalificacion(), e.getId());
                              }
                              generadorEncuestas.generarLote(arbolEncuestas, cantidad);
                              for (const Encuesta &e : arbolEncuestas.obtenerOrdenadas()) {
                                  servicio.guardarEncuesta(encuestaAJson(e));
                              }
                          }
                          responder(res, 200,
                                    {{"estado", "regenerado"},
                                     {"total", arbolEncuestas.getCantidad()}});
                      } catch (const std::exception &excepcion) {
                          responder(res, 500, {{"detail", excepcion.what()}});
                      }
                  });

    servidor.Delete(R"(/api/encuestas/([^/]+))",
                    [&arbolEncuestas, &encuestasMutex,
                     &servicio](const httplib::Request &req, httplib::Response &res) {
                        try {
                            const std::string id = req.matches[1].str();
                            bool eliminado = false;
                            {
                                std::lock_guard<std::mutex> bloqueo(encuestasMutex);
                                if (req.has_param("calificacion")) {
                                    int cal = std::stoi(req.get_param_value("calificacion"));
                                    eliminado = arbolEncuestas.eliminar(cal, id);
                                } else {
                                    for (const auto &e : arbolEncuestas.obtenerOrdenadas()) {
                                        if (e.getId() == id) {
                                            eliminado =
                                                arbolEncuestas.eliminar(e.getCalificacion(), id);
                                            break;
                                        }
                                    }
                                }
                            }
                            if (!eliminado) {
                                responder(res, 404,
                                          {{"detail", "Encuesta no encontrada en el ABB."}});
                                return;
                            }
                            servicio.eliminarEncuesta(id);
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
