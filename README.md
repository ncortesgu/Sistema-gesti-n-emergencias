# Sistema de gestión de emergencias (SGE) — versión 2.0

> **Versión 2.0 — noviembre de 2026.**

Recibe reportes de emergencias **por texto o voz**, los clasifica automáticamente por
**gravedad** y **organismo responsable**, y los encola en las **colas de prioridad** de cada
departamento (`bomberos`, `policia`, `ambulancia`, `defensa_civil`). Corre sobre un **mapa
real de Bogotá** (localidades y red vial), asigna unidades por calles con **Dijkstra**,
calcula encuestas de satisfacción con un **ABB** y audita todo en **PostgreSQL**.

- **Manual de uso:** [`docs/MANUAL_USUARIO.md`](docs/MANUAL_USUARIO.md)
- **Estructuras de datos (qué, por qué y cómo):** [`docs/ESTRUCTURAS_DATOS.md`](docs/ESTRUCTURAS_DATOS.md)
- **Mapa real:** [`docs/MAPA.md`](docs/MAPA.md)
- **Auditoría PostgreSQL:** [`docs/AUDITORIA.md`](docs/AUDITORIA.md)
- **Guía técnica:** [`README_EMERGENCIAS.md`](README_EMERGENCIAS.md)
- **Cambios de la versión:** [`CHANGELOG.md`](CHANGELOG.md)

---

## Versión 2.0

Esta entrega agrega sobre la versión inicial:

- mapa real de Bogotá con localidades y red vial;
- rutas calculadas con **Dijkstra** y asignación automática de unidades;
- auto-despacho y auto-resolución con unidades que se mueven por el mapa;
- simulador de emergencias por localidad;
- encuestas de satisfacción con **ABB**;
- auditoría en **PostgreSQL normalizada hasta 3FN**, con descripciones en lenguaje natural;
- panel `#/auditoria` con búsqueda por ID, detalle Campo / Antes / Después y exportación CSV.

---

## Estructuras de datos (requisito de la práctica)

El proyecto integra las tres estructuras lineales de la práctica y suma tres estructuras
no lineales que resuelven problemas reales del sistema:

| # | Estructura | Implementación | Dónde está | Para qué sirve |
|---|---|---|---|---|
| 1 | **Cola (FIFO)** | `std::queue` | `include/service/ProcesadorEmergencias.h` | Entrada de reportes: se clasifican en el orden en que llegaron. |
| 2 | **Cola con prioridad** | `std::priority_queue` | `include/service/GestorDepartamentos.h` | Colas por departamento: sale primero la emergencia más grave. |
| 3 | **Arreglo dinámico** | `std::vector` | `include/service/ProcesadorEmergencias.h` | Lote de emergencias clasificadas (`procesarTodas`). |
| 4 | **Árbol binario de búsqueda** | `ArbolEncuestas` (ABB) | `include/service/ArbolEncuestas.h` | Encuestas de satisfacción ordenadas por `(calificación, id)`; histograma, mínimo, máximo y rangos. |
| 5 | **Grafo ponderado dirigido** | `GrafoVial` + Dijkstra | `include/service/GrafoVial.h` | Red vial real de Bogotá; ruta y ETA de la unidad que atiende. |
| 6 | **Base de datos relacional** | PostgreSQL 16 | `db/init/` + `Auditoria` | Estado operativo y auditoría append-only con triggers y hash SHA-256. |

```
Texto / Audio  →  (1) COLA FIFO (std::queue)        ProcesadorEmergencias.colaEntrada
                       │ clasificar
                       ▼
                (2) COLA CON PRIORIDAD (heap)       GestorDepartamentos.departamentos
                       │ atender
                       ▼
                (5) GRAFO VIAL + DIJKSTRA           GrafoVial / GestorRecursos
                       │ ruta y ETA
                       ▼
                (6) POSTGRESQL                      sge.* + auditoria.eventos
                       ▲
                (4) ABB DE ENCUESTAS                ArbolEncuestas
```

El detalle del **qué**, el **por qué**, el **cómo**, la complejidad y las alternativas
descartadas está en [`docs/ESTRUCTURAS_DATOS.md`](docs/ESTRUCTURAS_DATOS.md).

### Documentación del proyecto

| Documento | Contenido |
|---|---|
| [`docs/MANUAL_USUARIO.md`](docs/MANUAL_USUARIO.md) | Manual de usuario: instalación, panel web, consola C++, API y problemas frecuentes. |
| [`docs/ESTRUCTURAS_DATOS.md`](docs/ESTRUCTURAS_DATOS.md) | Qué y por qué se eligió cada estructura de datos, y cómo se usa. |
| [`docs/MAPA.md`](docs/MAPA.md) | Datos reales de Bogotá, zonas por departamento, grafo, Dijkstra y simulación. |
| [`docs/AUDITORIA.md`](docs/AUDITORIA.md) | Esquema PostgreSQL normalizado, triggers, hash encadenado, consultas y API. |
| [`docs/DECLARACION_IA.md`](docs/DECLARACION_IA.md) | Declaración de uso de inteligencia artificial para la entrega. |
| [`README_EMERGENCIAS.md`](README_EMERGENCIAS.md) | Guía técnica de la integración con el clasificador y el panel. |
| Documentación en línea del código | Comentarios `/** ... */` (estilo Doxygen) en las cabeceras C++ y JSDoc en `app.js`. |

### Uso de herramientas de inteligencia artificial

Por exigencia de la práctica se declara el porcentaje del proyecto desarrollado con ayuda
de herramientas de inteligencia artificial:

**Estimación: ≈ 80 % del proyecto fue desarrollado con asistencia de IA.**

| Componente | Estimación con IA | Aporte manual del equipo |
|---|---|---|
| Modelos y clases base C++ (`model/`) | ~75 % | Modelo de dominio, relaciones y decisiones de diseño |
| Servicios C++ (`service/`) | ~85 % | Integración de colas, grafo, auto-despacho y depuración |
| Clasificador Python (`servicios/clasificador/`) | ~85 % | Prompts, reglas de negocio, guardarraíles y pruebas |
| Panel web y Leaflet (`Panel-de-Emergencias-Pixel/`) | ~85 % | Diseño de interfaz, accesibilidad y validación visual |
| PostgreSQL, triggers y auditoría | ~85 % | Revisión del modelo, normalización y consultas de prueba |
| Documentación | ~90 % | Verificación contra el código real y redacción final |
| Docker, scripts y configuración | ~80 % | Pruebas de integración, puertos y puesta en marcha |

La estimación se calculó por volumen de código y tiempo de trabajo: se contabilizó como
«IA» el código y el texto generados por el asistente, y como manual la escritura del modelo
de dominio, la integración entre módulos, la depuración, las pruebas (`pytest`), la
compilación con CMake y la decisión de qué estructura usar en cada punto. El equipo revisó
y corrigió personalmente todo el material generado antes de incluirlo. El detalle está en
[`docs/DECLARACION_IA.md`](docs/DECLARACION_IA.md).

---

## Arquitectura

```
Panel web (Leaflet · Bogotá)                Consola C++
        |  texto / audio / mapa                    |
        v                                          v
FastAPI (servicios/clasificador)             ClienteClasificador
  |-- /panel/  -> sirve el panel             (consola independiente)
  |-- /clasificar / /procesar-audio
  |-- /api/... -> proxy HTTP (colas, mapa, auditoría, encuestas)
  |-- Laya local / Jev / reglas
        |
        v
Motor C++ (core, src/ui/main_servidor.cpp)
  |-- ServicioOperaciones
  |-- GestorDepartamentos   (colas con prioridad)
  |-- GrafoVial + Dijkstra  (red vial real de Bogotá)
  |-- ArbolEncuestas        (ABB de satisfacción)
  |-- SimuladorEmergencias  (reportes al azar por localidad)
        |
        +--> PostgreSQL 16
               |-- sge.*              (estado operativo)
               |-- auditoria.eventos  (append-only + triggers + hash)
        |
        v
whisper.cpp (whisper-server) <- audio
```

- El panel usa el motor C++ por HTTP; no tiene cola, mapa ni historial simulados.
- La consola C++ es otro proceso y mantiene su propia instancia de colas.
- Las unidades se cargan desde `config/unidades.json` y se rehidratan de PostgreSQL.
- Sin PostgreSQL el motor sigue operando en memoria; `/salud` lo informa.

## Componentes principales

| Componente | Función |
|---|---|
| `src/model/` | Modelo de dominio: `Emergencia`, `Usuario`, `Unidad`, `Encuesta`, `ZonaCiudad`, `coordenadas`, `Ruta`. |
| `src/service/GestorDepartamentos.*` | Colas con prioridad por departamento. |
| `src/service/ProcesadorEmergencias.*` | Cola FIFO de entrada, clasificación y registro en las colas. |
| `src/service/GestorRecursos.*` | Flota de unidades y asignación por ruta vial. |
| `src/service/GrafoVial.*` | Grafo de la red vial, Dijkstra, Haversine y reconstrucción de rutas. |
| `src/service/ZonasCiudad.*` | Localidades, point-in-polygon y conversión lat/lng ↔ cuadrícula. |
| `src/service/ArbolEncuestas.*` | ABB de encuestas (insertar, buscar, rango, mínimo/máximo, eliminar). |
| `src/service/SimuladorEmergencias.*` | Reportes aleatorios coherentes con las zonas. |
| `src/service/Auditoria.*` | Persistencia y eventos en PostgreSQL (libpq, opcional). |
| `src/service/ServicioOperaciones.*` | API de operación del motor (colas, atenciones, unidades, mapa, simulación). |
| `src/ui/main_servidor.cpp` | Servidor HTTP del motor C++ (`/api/...`). |
| `src/ui/main_emergencias.cpp` | Consola C++ con menú de texto, audio, micrófono y colas. |
| `db/init/` | Esquema, triggers de auditoría y vistas de PostgreSQL. |
| `servicios/clasificador/app/` | API FastAPI, proveedores (Laya, Jev, reglas), guardarraíles y proxy al motor C++. |
| `Panel-de-Emergencias-Pixel/` | Panel web (HTML, CSS, JS y Leaflet) servido por FastAPI. |
| `scripts/generar_mapa_bogota.py` | Genera `config/mapa.json` y el GeoJSON desde datos abiertos. |
| `servicios/clasificador/pruebas/` | 54 pruebas automáticas sin descargar modelos ni llamar a OpenRouter. |

## Requisitos

- Docker Desktop con Docker Compose, **o** CMake 3.20+, compilador C++17 y Python 3.10+.
- La primera ejecución descarga el modelo Whisper `small` (~465 MB) y el checkpoint de Laya.

## Puesta en marcha

### Con Docker

```powershell
Copy-Item .env.example .env
docker compose up -d --build postgres whisper-modelos core whisper clasificador
docker compose ps
curl.exe http://127.0.0.1:8100/salud
```

El panel queda en `http://localhost:8100/` y se sirve desde el mismo FastAPI (no hace falta
otro contenedor ni otro puerto). Editar el panel exige `docker compose build clasificador`;
editar el motor C++, `docker compose build core`.

### Compilación local

```powershell
cmake --preset mingw
cmake --build --preset mingw -j 4
.\build\sistema_emergencias.exe      # consola C++
.\build\servidor_emergencias.exe     # motor de colas (API)
```

El panel y el clasificador en local:

```powershell
cd servicios\clasificador
.\.venv\Scripts\python.exe -m uvicorn app.main:app --port 8100
```

## API

Todas las rutas se sirven en `http://localhost:8100`.

| Método | Ruta | Uso |
|---|---|---|
| `GET` | `/salud` | Estado del clasificador, audio, colas y unidades. |
| `POST` | `/clasificar` | Texto → severidad, departamentos y confianza. |
| `POST` | `/procesar-audio` | Audio → transcripción + clasificación. |
| `POST` | `/transcribir` | Audio → solo texto. |
| `POST` | `/calentar` | Fuerza la carga del modelo Laya. |
| `GET` | `/api/colas` | Emergencias para la vista de colas y el mapa. |
| `POST` | `/api/emergencias` | Encola una emergencia clasificada. |
| `GET` | `/api/emergencias` | Lista con filtros `estado` y `departamento`. |
| `GET` | `/api/emergencias/{id}` | Detalle de una emergencia. |
| `POST` | `/api/emergencias/{id}/atender` | Atiende en un departamento. |
| `GET` | `/api/unidades` | Flota de unidades con zona y lat/lng. |
| `POST` | `/api/unidades` | Registra una unidad (`lat`/`lng` o `x`/`y`). |
| `POST` | `/api/unidades/{id}/liberar` | Libera una unidad. |
| `GET` | `/api/mapa` | Nodos, aristas, bbox, zonas e instalaciones reales. |
| `GET` | `/api/simulacion/estado` | Estado de la simulación. |
| `POST` | `/api/simulacion/paso` | Genera `{cantidad}` emergencias al azar. |
| `POST` | `/api/simulacion/iniciar` | Inicia generación automática cada `{intervalo_seg}`. |
| `POST` | `/api/simulacion/detener` | Detiene la generación automática. |
| `GET` | `/api/automatizacion/estado` | Estado del auto-despacho y atenciones activas. |
| `POST` | `/api/automatizacion/iniciar` / `detener` | Controla el auto-despacho. |
| `POST` | `/api/automatizacion/paso` | Avanza el reloj de atención manualmente. |
| `POST` | `/api/flota/regenerar` | Flota aleatoria dentro de las zonas. |
| `POST` | `/api/operaciones/inicializar` | Reinicia y siembra flota + emergencias. |
| `POST` | `/api/operaciones/reiniciar` | Borra las colas y recarga las unidades. |
| `GET` | `/api/auditoria` | Eventos de auditoría con filtros y paginación. |
| `GET` | `/api/auditoria/resumen` | Totales por tipo y último evento. |
| `GET` | `/api/auditoria/export.csv` | Exporta la auditoría filtrada. |
| `GET` | `/api/encuestas` | ABB completo: histograma, mínimo, máximo y lista. |
| `GET` | `/api/encuestas/rango?min=&max=` | Búsqueda podada del ABB. |
| `POST` | `/api/encuestas` | Inserta una encuesta. |
| `POST` | `/api/encuestas/regenerar` | Regenera N encuestas sintéticas. |
| `DELETE` | `/api/encuestas/{id}` | Elimina una encuesta del ABB. |

Ejemplo de reporte con ubicación real:

```powershell
curl.exe -X POST http://127.0.0.1:8100/api/emergencias `
  -H "Content-Type: application/json" `
  -d '{"texto":"Se esta incendiando un apartamento y hay una persona atrapada","severidad":1,"departamentos":["bomberos","ambulancia"],"lat":4.6483,"lng":-74.0833,"zona":"teusaquillo"}'
```

La API de clasificación **no devuelve teléfono ni coordenadas**: el panel envía `lat/lng` al
motor al encolar y el motor calcula `x/y` sobre la cuadrícula interna de 0 a 1000, la
localidad y los departamentos de la zona.

## Configuración

| Variable | Defecto | Descripción |
|---|---|---|
| `PROVEEDOR` | `laya` | `laya`, `jev` o `reglas`. |
| `FALLBACK_REGLAS` | `true` | Usar reglas si el proveedor falla. |
| `CONFIANZA_MINIMA` | `0.55` | Umbral para marcar revisión humana. |
| `UMBRAL_APOYO` | `0.55` | Probabilidad mínima para sumar un departamento de apoyo. |
| `LAYA_MODEL` | `multilingual` | Checkpoint de Laya. |
| `OPENROUTER_API_KEY` | vacío | Clave para Jev. |
| `WHISPER_MODEL` | `small` | Modelo de whisper.cpp. |
| `WHISPER_LANGUAGE` | `es` | Idioma de whisper.cpp. |
| `CORE_URL` | `http://127.0.0.1:9000` | URL del motor C++ usada por FastAPI. |
| `CPP_API_PORT` | `9000` | Puerto interno del motor C++. |
| `CPP_API_PUERTO` | `9000` | Puerto del motor C++ publicado en el host. |
| `UNIDADES_FILE` | `/app/config/unidades.json` | Flota de unidades que carga el motor C++. |
| `MAPA_FILE` | `/app/config/mapa.json` | Mapa real (nodos, aristas, zonas, bbox). |
| `POSTGRES_DB` | `sge` | Base de datos. |
| `POSTGRES_USER` | `sge` | Usuario de PostgreSQL. |
| `POSTGRES_PASSWORD` | `sge` | Contraseña de PostgreSQL. |
| `POSTGRES_PUERTO` | `5432` | Puerto de PostgreSQL en el host. |
| `DATABASE_URL` | `postgresql://sge:sge@postgres:5432/sge` | Conexión a PostgreSQL. Vacía = sin auditoría. |
| `SIMULACION_INICIAL` | `1` | Sembrar flota y emergencias al arrancar. |
| `UNIDADES_POR_DEPARTAMENTO` | `3` | Unidades iniciales por departamento. |
| `EMERGENCIAS_INICIALES` | `10` | Emergencias iniciales de la simulación. |
| `AUTODESPACHO` | `1` | Asigna unidades y resuelve atenciones automáticamente. |
| `MINUTOS_POR_SEGUNDO` | `1` | Minutos simulados por segundo real en el auto-despacho. |
| `WITH_LAYA` | `1` | `0` para una imagen sin Laya (solo Jev/reglas). |
| `CLASIFICADOR_PUERTO` | `8100` | Puerto del clasificador en el host. |
| `CLASIFICADOR_URL` | `http://127.0.0.1:8100` | URL que usa la consola C++. |
| `PANEL_DIR` | `/app/panel` | Carpeta del panel dentro del contenedor. |

## Auto-despacho y auto-resolución

Con `AUTODESPACHO=1` el motor, cada segundo:

1. Ordena las emergencias pendientes por severidad y antigüedad.
2. Para cada departamento sin atender, saca la emergencia de su cola y asigna la unidad
   libre con menor **ETA** por la red vial (Dijkstra).
3. Avanza el reloj de la atención (`MINUTOS_POR_SEGUNDO`) y, al terminar la ruta y la
   resolución, marca la emergencia como atendida, libera la unidad y escribe
   `despacho.asignado` / `atencion.resuelta` en la auditoría.

El panel muestra el estado en **Mapa → Auto-despacho** y en cada fila de **Colas**
(`EN CAMINO` / `ATENDIENDO`, unidad y segundos restantes). Se puede pausar, reanudar o
avanzar manualmente desde `/api/automatizacion/*`.

## PostgreSQL

```powershell
docker compose up -d postgres core
docker compose exec postgres psql -U sge -d sge -c "SELECT * FROM auditoria.vista_eventos LIMIT 5;"
```

El esquema se crea la primera vez con los scripts de `db/init/`. Está normalizado hasta
**3FN**: no hay JSON ni listas en las tablas; las rutas y atenciones viven en tablas
propias y la auditoría guarda un renglón atómico por campo. La auditoría es **append-only**,
con triggers y hash SHA-256 encadenado. Detalle completo en
[`docs/AUDITORIA.md`](docs/AUDITORIA.md).

> Si vienes de la versión anterior con JSONB, borra el volumen y vuelve a crear la base:
> `docker compose down -v` y `docker compose up -d postgres core`.

> En Windows, CMake desactiva libpq por defecto (`SGE_CON_POSTGRES=OFF`) porque la
> libpq de Strawberry exporta símbolos `pthread` que chocan con el runtime de
> `std::thread`. Docker (Linux) la activa siempre. Si tienes una libpq compatible,
> configura con `-DSGE_CON_POSTGRES=ON`.

## Pruebas automáticas

```powershell
cd servicios\clasificador
python -m pytest
python -m ruff check app pruebas
```

Resultado esperado: `54 passed` y `All checks passed!`. Las pruebas no descargan Laya ni
llaman a OpenRouter: usan reglas, proveedores simulados y un Whisper falso. En C++:

```powershell
.\build\pruebas_grafo.exe
.\build\pruebas_zonas.exe
```

## Clasificación

- **Severidad:** 1 crítica · 2 alta · 3 media · 4 baja · 5 informativa.
- **Departamentos:** `bomberos`, `policia`, `ambulancia`, `defensa_civil` (sin `transito`).
- La prioridad de la cola usa directamente la severidad: **1 se atiende primero**.
- Guardarraíles deterministas corrigen casos evidentes: incendio con atrapado, robo del
  pasado, inundación, choque sin heridos, bromas y consultas informativas.
- Detalle de prompts, reglas y proveedores: [`README_EMERGENCIAS.md`](README_EMERGENCIAS.md).

## Problemas frecuentes

- **Docker no responde:** abre Docker Desktop y espera a que el motor termine de iniciar.
- **El puerto 8100 está ocupado:** cambia `CLASIFICADOR_PUERTO` y `CLASIFICADOR_URL` en
  `.env` y reinicia el clasificador.
- **Laya tarda la primera vez:** está descargando el checkpoint; llama a `POST /calentar`.
- **Jev responde 401/402:** revisa `OPENROUTER_API_KEY` y el saldo de OpenRouter.
- **El micrófono del panel no funciona:** ábrelo por `http://localhost:8100/` o por HTTPS.
- **No hay unidades en el mapa:** usa **Regenerar flota** en el mapa o revisa
  `config/unidades.json`.
- **El mapa queda sin fondo:** no hay internet para las teselas de OpenStreetMap; las
  localidades, vías y marcadores siguen funcionando.
- **`/salud` muestra `auditoria.conectada: false`:** PostgreSQL no está arriba o
  `DATABASE_URL` es incorrecta. Ejecuta `docker compose up -d postgres`.
- **La auditoría no crece:** revisa `docker compose logs core`; el motor funciona en modo
  memoria si libpq no está disponible.

La lista completa está en el [manual de usuario](docs/MANUAL_USUARIO.md).

## Seguridad

- No subas `.env` al repositorio.
- La API no tiene autenticación: es una demo académica, no la publiques directamente en
  internet. La clave de OpenRouter se usa solo en el contenedor del clasificador.
