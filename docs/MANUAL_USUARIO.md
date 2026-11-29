# Manual de usuario — Sistema de Gestión de Emergencias (SGE) v2.0

> **Versión 2.0 — noviembre de 2026.**
> Guía práctica para usar el sistema: qué hace cada pantalla, cómo se reporta una
> emergencia, cómo se atienden las colas, cómo se mueven las unidades y qué significa
> cada dato. Para el detalle técnico de las estructuras de datos ver
> [ESTRUCTURAS_DATOS.md](ESTRUCTURAS_DATOS.md).

---

## 1. Qué es el sistema

El SGE recibe reportes de emergencias **por texto o por voz**, los clasifica
automáticamente (gravedad + organismo responsable) y los coloca en la **cola de prioridad**
del departamento correspondiente:

| Severidad | Etiqueta | Prioridad en la cola |
|---|---|---|
| 1 | Crítica | 1 — se atiende **primero** |
| 2 | Alta | 2 |
| 3 | Media | 3 |
| 4 | Baja | 4 |
| 5 | Informativa | 5 |

Departamentos: **bomberos**, **policia**, **ambulancia**, **defensa_civil**.

El sistema tiene dos interfaces:

- **Panel web** (recomendado): `http://localhost:8100/` — se abre en el navegador.
- **Consola C++** (alternativa): programa de terminal con menú de opciones.

---

## 2. Puesta en marcha

### Opción A — Docker (todo junto)

```powershell
Copy-Item .env.example .env
docker compose up -d --build postgres whisper-modelos core whisper clasificador
docker compose ps
```

La primera vez se descargan el modelo Whisper (`small`, ~465 MB) y el checkpoint de Laya.
Verifique que todo está arriba consultando el estado:

```powershell
curl.exe http://127.0.0.1:8100/salud
```

Respuesta esperada:

```json
{
  "estado": "ok",
  "proveedor": "laya",
  "checks": { "clasificador": true, "audio": true, "colas": true, "unidades": true }
}
```

### Opción B — Compilación local

```powershell
cmake --preset mingw
cmake --build --preset mingw -j 4
.\build\sistema_emergencias.exe      # consola
.\build\servidor_emergencias.exe     # motor de colas (API)
```

### Opción C — Solo el panel y el motor, sin Docker

```powershell
cd servicios\clasificador
python -m venv .venv
.\.venv\Scripts\python.exe -m pip install -r requirements.txt
.\.venv\Scripts\python.exe -m uvicorn app.main:app --port 8100
```

En otra terminal, el motor C++ con las colas:

```powershell
.\build\servidor_emergencias.exe
```

---

## 3. Guía del panel web

El panel se sirve desde el propio clasificador: la raíz (`http://localhost:8100/`) redirige
a `/panel/`. Todas las llamadas van al mismo origen, así que no hay problemas de CORS.

Barra lateral (6 secciones + configuración):

| Sección | Para qué sirve |
|---|---|
| **Estado** | Semáforo de salud: clasificador, audio, colas, mapa, auditoría y simulación. |
| **Ingreso** | Reportar una emergencia por texto, audio o micrófono y ubicarla en el mapa. |
| **Colas** | Cola operativa por departamento, ordenada por prioridad. Botón «Atender». |
| **Mapa** | Mapa real de Bogotá: localidades, vías, rutas Dijkstra, simulación y flota. |
| **Encuestas** | ABB de satisfacción: histograma, mínimo/máximo, rangos y CRUD. |
| **Auditoría** | Registro PostgreSQL append-only de todo lo que ocurre. |
| **Configuración** | API, proveedor, refresco, audio y registro de unidades. |

### 3.1 Reportar una emergencia (Ingreso)

1. Abra **Ingreso**.
2. Elija el modo:
   - **Texto**: escriba el relato (mínimo 3 caracteres, máximo 4000).
   - **Audio**: suba un archivo (`.wav`, `.mp3`, `.m4a`, `.ogg`, `.flac`, `.webm`, `.aac`)
     o use el **micrófono** (grabe hasta 120 s).
3. Opcional: haz clic en el **mapa real** de la barra lateral. El panel muestra la latitud,
   la longitud, la localidad y los departamentos que operan allí. Si no seleccionas un punto,
   la emergencia queda sin ubicación y no se le puede asignar una ruta vial.
4. Pulse **Clasificar**. El sistema devuelve severidad, departamentos, confianza e informe.
5. Revise el resultado:
   - Si aparece el aviso **«Revisión humana recomendada»**, la confianza fue baja: confirme
     los departamentos antes de encolar.
6. Pulse **Encolar en la cola**. El reporte entra en la cola del departamento asignado.

> El micrófono del navegador solo funciona en `localhost` o por HTTPS.

### 3.2 Trabajar las colas (Colas)

- La tabla muestra una fila por emergencia activa, ordenada por **prioridad**: primero la
  más grave. El número de la izquierda (01, 02, …) es el orden de atención.
- **Filtros**: por departamento, por severidad y por texto (busca ID, descripción o unidad).
- Cada fila muestra: severidad, chips de los departamentos, hora, zona, confianza y la
  **unidad asignada** (si el backend asignó alguna).
- El **auto-despacho** puede mostrar `EN CAMINO · AMB-01 · 18 s` o
  `ATENDIENDO · BOM-02 · 9 s`; al terminar, la emergencia se marca atendida y la unidad
  queda disponible.
- **Atender**: cierre manual de la atención **en ese departamento**. Atender en bomberos no
  cierra la cola de ambulancia: cada departamento mantiene su propio estado.
- **Detalle**: abre la ficha completa, con la ruta, la unidad, el ETA y el estado por
  departamento.

### 3.3 Mapa real de Bogotá (Mapa)

- Localidades reales y red vial arterial (Datos Abiertos Bogotá). Las teselas de
  OpenStreetMap son opcionales.
- Marcadores de emergencia por severidad, unidades y **ruta Dijkstra resaltada** con halo,
  línea del color del departamento y punto de destino.
- Las unidades **se mueven** por la ruta mientras están en camino; el marcador cambia a
  `ATENDIENDO` cuando llegan.
- Filtros de severidad y departamento: solo cambian la vista, no las colas reales.
- Panel **Simulación**: iniciar/detener, generar un lote, regenerar la flota y reiniciar la
  operación completa.
- Panel **Auto-despacho**: el motor asigna la unidad con menor ETA y resuelve la atención al
  terminar la ruta. Muestra en curso, en camino, atendiendo y resueltas; permite pausar,
  reanudar y avanzar el reloj manualmente.
- Panel **Zonas**: cuántas emergencias hay en cada localidad y qué departamentos operan.
- Al hacer clic en una unidad se abre su ficha (ID, departamento, estado, zona y lat/lng).

### 3.4 Encuestas (Encuestas)

- Histograma de 1★ a 5★ calculado desde el ABB del motor.
- Tarjetas de **peor** y **mejor** encuesta (mínimo y máximo del árbol).
- Filtros rápidos por rango (todas, críticas 1–2★, regulares 3★, positivas 4–5★).
- Formulario para insertar una encuesta y botón para eliminar.
- **Generar muestras** reemplaza el árbol por 25 encuestas sintéticas.

### 3.5 Auditoría (Auditoría)

- Registro **append-only** en PostgreSQL, normalizado hasta **3FN**: cada emergencia,
  atención, unidad, encuesta y evento de simulación queda guardado en filas atómicas.
- Cada fila resume el hecho en lenguaje natural, por ejemplo:
  `La unidad AMB-01 terminó de atender la emergencia EMG-1001 en bomberos.`
- Filtros por tipo, entidad, **ID o referencia** y texto. En el campo de ID puedes escribir
  `EMG-1001`, `AMB-01` o `ENC-1001`; también funciona con **Enter**.
- El detalle muestra una tabla **Campo / Antes / Después**, no un bloque JSON.
- **Exportar CSV** descarga hasta 5000 eventos con los filtros actuales.
- La tabla no se puede editar ni borrar desde la aplicación; los triggers lo impiden.

### 3.6 Base de datos y reinicio

- La base guarda el estado operativo y la auditoría en PostgreSQL.
- Para empezar de cero con el esquema v2.0:

```powershell
docker compose down -v
docker compose up -d postgres core clasificador
```

`down -v` elimina el volumen anterior. La base se vuelve a crear con `db/init/`.

> Si vienes de una versión con JSONB, este paso es obligatorio: el esquema cambió a
> tablas normalizadas.

### 3.7 Configuración (enlace ⚙)

- **Conexión**: URL base de la API y rutas. Normalmente se deja vacío porque el panel usa el
  mismo origen.
- **Proveedor**: `laya` (local), `jev` (OpenRouter) o `reglas` (respaldo determinista).
- **Refresco de colas**: cada cuántos segundos se actualizan las colas (10, 12 o 15).
- **Límite de audio**: tamaño máximo del archivo (10, 15, 25 o 30 MB).
- **Unidades**: alta con ID, departamento, latitud, longitud, efectividad y velocidad. Se
  guardan en `config/unidades.json` y en PostgreSQL.
- **Auditoría**: acceso directo y exportación; ya no hay historial en `localStorage`.

> Para que aparezcan unidades en el mapa, usa **Regenerar flota** o registra unidades con
> coordenadas dentro de Bogotá.

---

## 4. Guía de la consola C++

Ejecute `.\build\sistema_emergencias.exe`. Menú principal:

| Opción | Qué hace |
|---|---|
| `1` | Encolar una emergencia por **texto**. |
| `2` | Encolar una emergencia por **archivo de audio**. |
| `3` | **Grabar** con el micrófono y encolar el audio (8 s por defecto, máximo 30 s). |
| `4` | **Procesar** la siguiente solicitud de la cola de entrada (FIFO). |
| `5` | Procesar **todas** las pendientes de una vez. |
| `6` | **Atender** la emergencia más urgente de un departamento. |
| `7` | Ver el **estado** de las colas (qué departamentos tienen pendientes). |
| `8` | Cambiar el proveedor de clasificación. |
| `9` | Listar **micrófonos** disponibles. |
| `0` | Salir. |

Ejemplo de sesión:

```
Opción: 1
Describe la emergencia: Se está incendiando un apartamento y hay una persona atrapada
Emergencia encolada. Pendientes: 1. Usa la opción 4 o 5 para clasificarla.

Opción: 4                 <- clasifica la primera encolada (orden de llegada)

Opción: 7
Estado de las colas:
 - bomberos: con emergencias
 - ambulancia: con emergencias
 - policia: vacía
 - defensa_civil: vacía
Pendientes por clasificar: 0

Opción: 6                 <- atiende la más grave de un departamento
Elige el número o el nombre: 1
>>> ATENDIENDO EN bomberos (prioridad 1)
```

> La consola es un proceso independiente: mantiene **su propia** instancia de las colas. Para
> una única fuente de verdad use el panel web junto con el motor `core`.

---

## 5. API (para integraciones)

Todas las rutas se sirven en `http://localhost:8100`.

### Clasificación

| Método | Ruta | Uso |
|---|---|---|
| `GET` | `/salud` | Estado del clasificador, audio, colas y unidades. |
| `POST` | `/clasificar` | Texto → severidad, departamentos, confianza. |
| `POST` | `/procesar-audio` | Audio → transcripción + clasificación. |
| `POST` | `/transcribir` | Audio → solo texto. |
| `POST` | `/calentar` | Fuerza la carga del modelo Laya. |

### Operación (colas y unidades)

| Método | Ruta | Uso |
|---|---|---|
| `GET` | `/api/colas` | Emergencias para la vista de colas y el mapa. |
| `POST` | `/api/emergencias` | Encola una emergencia ya clasificada. |
| `GET` | `/api/emergencias` | Lista con filtros `estado` y `departamento`. |
| `GET` | `/api/emergencias/{id}` | Detalle de una emergencia. |
| `POST` | `/api/emergencias/{id}/atender` | Atiende en un departamento (`departamento`, `atendida`). |
| `PATCH` | `/api/emergencias/{id}` | Alternativa de atención. |
| `GET` | `/api/unidades` | Flota de unidades con zona y lat/lng. |
| `POST` | `/api/unidades` | Registra una unidad. |
| `POST` | `/api/unidades/{id}/liberar` | Libera una unidad. |
| `GET` | `/api/mapa` | Localidades, red vial, bbox e instalaciones. |
| `POST` | `/api/simulacion/paso` | Genera emergencias al azar. |
| `POST` | `/api/simulacion/iniciar` / `detener` | Controla el generador automático. |
| `POST` | `/api/flota/regenerar` | Flota aleatoria por zona. |
| `POST` | `/api/operaciones/inicializar` | Reinicia y siembra flota + emergencias. |
| `POST` | `/api/operaciones/reiniciar` | Borra las colas y recarga las unidades. |
| `GET` | `/api/auditoria` | Eventos con filtros y paginación. |
| `GET` | `/api/auditoria/resumen` | Resumen por tipo. |
| `GET` | `/api/auditoria/export.csv` | Exportación CSV. |
| `GET` | `/api/encuestas` | ABB: histograma, extremos y lista. |
| `GET` | `/api/encuestas/rango?min=&max=` | Búsqueda por rango. |
| `POST` | `/api/encuestas` | Inserta una encuesta. |
| `POST` | `/api/encuestas/regenerar` | Genera N encuestas. |
| `DELETE` | `/api/encuestas/{id}` | Elimina una encuesta. |

### Ejemplos

```powershell
# Reportar una emergencia
curl.exe -X POST http://127.0.0.1:8100/api/emergencias `
  -H "Content-Type: application/json" `
  -d '{"texto":"Se esta incendiando un apartamento y hay una persona atrapada","severidad":1,"departamentos":["bomberos","ambulancia"],"lat":4.6483,"lng":-74.0833,"zona":"teusaquillo"}'

# Atender en bomberos
curl.exe -X POST http://127.0.0.1:8100/api/emergencias/EMG-1001/atender `
  -H "Content-Type: application/json" `
  -d '{"departamento":"bomberos","atendida":true}'
```

---

## 6. Problemas frecuentes

| Síntoma | Causa probable | Solución |
|---|---|---|
| El panel no carga | El clasificador no está arriba | `docker compose ps` y revise `docker compose logs clasificador` |
| `/salud` devuelve `degradado` | Whisper o el motor C++ no responden | Revise los contenedores `whisper` y `core` |
| `laya_listo: false` | El modelo se está descargando/cargando | Espere o llame `POST /calentar` |
| Clasificación incorrecta | El modelo interpretó mal el relato | Use el botón de reporte y marque para revisión humana |
| El micrófono no funciona | Navegador sin permiso o página en HTTP | Use `localhost` o HTTPS y acepte el permiso |
| No hay unidades en el mapa | Flota vacía | Use **Regenerar flota** en el mapa o registre unidades |
| El mapa no muestra fondo | Sin internet para OSM | Las localidades y vías locales siguen visibles |
| `auditoria.conectada: false` | PostgreSQL caído o sin `DATABASE_URL` | `docker compose up -d postgres` y revise `logs core` |
| La consola no conecta | URL del clasificador incorrecta | Verifique `CLASIFICADOR_URL` en `.env` |
| Jev responde 401/402 | Clave o saldo de OpenRouter | Revise `OPENROUTER_API_KEY` y el saldo |
| Se ven acentos raros en la terminal | Codificación de la consola | `chcp 65001` o use Windows Terminal |

---

## 7. Uso de inteligencia artificial

El equipo declara que aproximadamente el **80 % del proyecto** se desarrolló con asistencia
de IA. La distribución por componente, las herramientas usadas y el trabajo realizado por
el equipo están en [DECLARACION_IA.md](DECLARACION_IA.md).

## 8. Referencias

- Guía técnica: [README_EMERGENCIAS.md](../README_EMERGENCIAS.md)
- Estructuras de datos: [ESTRUCTURAS_DATOS.md](ESTRUCTURAS_DATOS.md)
- Mapa y rutas: [MAPA.md](MAPA.md)
- Auditoría y normalización: [AUDITORIA.md](AUDITORIA.md)
- Declaración de IA: [DECLARACION_IA.md](DECLARACION_IA.md)
- Guía de instalación y API: [README.md](../README.md)
