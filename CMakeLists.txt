cmake_minimum_required(VERSION 3.20)

project(SistemaGestionEmergencias LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)

FetchContent_Declare(
    httplib
    URL https://github.com/yhirose/cpp-httplib/archive/refs/tags/v0.18.3.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
set(HTTPLIB_COMPILE OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(httplib)

FetchContent_Declare(
    json
    URL https://github.com/nlohmann/json/archive/refs/tags/v3.11.3.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(json)

FetchContent_Declare(
    miniaudio
    URL https://github.com/mackron/miniaudio/archive/refs/tags/0.11.22.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(miniaudio)

add_library(emergencias_core STATIC
    src/model/usuario.cpp
    src/model/coordenadas.cpp
    src/model/unidad.cpp
    src/model/emergencia.cpp
    src/model/Encuesta.cpp
    src/model/ZonaCiudad.cpp
    src/service/GestorDepartamentos.cpp
    src/service/GestorRecursos.cpp
    src/service/GrafoVial.cpp
    src/service/ZonasCiudad.cpp
    src/service/SimuladorEmergencias.cpp
    src/service/Auditoria.cpp
    src/service/ClienteClasificador.cpp
    src/service/GeneradorDatos.cpp
    src/service/ProcesadorEmergencias.cpp
    src/service/ServicioOperaciones.cpp
    src/service/GrabadorAudio.cpp
    src/service/ArbolEncuestas.cpp
    src/service/GeneradorEncuestas.cpp
)

target_include_directories(emergencias_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${miniaudio_SOURCE_DIR}
)

target_link_libraries(emergencias_core
    PUBLIC
        httplib::httplib
        nlohmann_json::nlohmann_json
)

# Auditoría PostgreSQL (libpq). Si no está instalada, el motor compila igual y
# funciona en modo sin base de datos; Docker siempre la instala.
if(WIN32)
    # En Windows, la libpq de algunas distribuciones (Strawberry) exporta sus
    # propios símbolos pthread y puede chocar con el runtime de std::thread.
    # Docker (Linux) la habilita por defecto; localmente se puede activar a mano.
    option(SGE_CON_POSTGRES "Habilitar auditoría PostgreSQL con libpq" OFF)
else()
    option(SGE_CON_POSTGRES "Habilitar auditoría PostgreSQL con libpq" ON)
endif()
if(SGE_CON_POSTGRES)
    find_package(PostgreSQL QUIET)
    if(PostgreSQL_FOUND)
        target_compile_definitions(emergencias_core PUBLIC SGE_CON_POSTGRES)
        target_include_directories(emergencias_core PUBLIC ${PostgreSQL_INCLUDE_DIRS})
        target_link_libraries(emergencias_core PUBLIC ${PostgreSQL_LIBRARIES})
        message(STATUS "Auditoría PostgreSQL habilitada (libpq).")
    else()
        message(STATUS "libpq no encontrada: auditoría PostgreSQL desactivada.")
    endif()
endif()

if(WIN32)
    target_link_libraries(emergencias_core PUBLIC ws2_32 ole32 uuid winmm)
else()
    find_package(Threads REQUIRED)
    target_link_libraries(emergencias_core PUBLIC Threads::Threads ${CMAKE_DL_LIBS} m)
endif()

if(MSVC)
    target_compile_options(emergencias_core PRIVATE /utf-8 /W3)
else()
    target_compile_options(emergencias_core PRIVATE -Wall -Wextra -g)
endif()

add_executable(demo_colas main.cpp)
target_link_libraries(demo_colas PRIVATE emergencias_core)
target_include_directories(demo_colas PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

add_executable(sistema_emergencias src/ui/main_emergencias.cpp)
target_link_libraries(sistema_emergencias PRIVATE emergencias_core)

add_executable(servidor_emergencias src/ui/main_servidor.cpp)
target_link_libraries(servidor_emergencias PRIVATE emergencias_core)
if(NOT MSVC)
    target_compile_options(servidor_emergencias PRIVATE -g)
endif()

if(MSVC)
    target_compile_options(demo_colas PRIVATE /utf-8)
    target_compile_options(sistema_emergencias PRIVATE /utf-8)
endif()

# Demo por consola del grafo vial (Dijkstra), aislado del servidor y del panel.
add_executable(demo_grafo src/ui/main_grafo.cpp)
target_link_libraries(demo_grafo PRIVATE emergencias_core)
if(MSVC)
    target_compile_options(demo_grafo PRIVATE /utf-8)
endif()

# Pruebas automáticas del grafo vial y de la asignación por calles (código 0 = todo bien).
add_executable(pruebas_grafo src/ui/pruebas_grafo.cpp)
target_link_libraries(pruebas_grafo PRIVATE emergencias_core)
if(MSVC)
    target_compile_options(pruebas_grafo PRIVATE /utf-8)
endif()
enable_testing()
add_test(NAME pruebas_grafo COMMAND pruebas_grafo)

# Pruebas del mapa real de Bogotá y de la simulación (sin PostgreSQL ni red).
add_executable(pruebas_zonas src/ui/pruebas_zonas.cpp)
target_link_libraries(pruebas_zonas PRIVATE emergencias_core)
if(MSVC)
    target_compile_options(pruebas_zonas PRIVATE /utf-8)
endif()
add_test(NAME pruebas_zonas COMMAND pruebas_zonas)

# ============================================================
# Módulo de Encuestas de Satisfacción (árbol de búsqueda binaria)
# Ejecutable aparte, aislado del resto del proyecto.
# ============================================================
add_executable(demo_encuestas src/ui/main_encuestas.cpp)
target_link_libraries(demo_encuestas PRIVATE emergencias_core)
if(MSVC)
    target_compile_options(demo_encuestas PRIVATE /utf-8)
endif()
