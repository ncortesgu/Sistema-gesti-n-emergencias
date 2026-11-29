# Mapa real de Bogotá D.C. — v2.0

> **Versión 2.0 — noviembre de 2026.**

El mapa táctico dejó de ser una cuadrícula sintética de 0–1000. Ahora usa las **localidades
reales** y la **red vial arterial** de Bogotá, y el motor sigue calculando rutas con
Dijkstra sobre un grafo ponderado.

## 1. Datos

| Archivo | Contenido | Fuente |
|---|---|---|
| `config/mapa.json` | Nodos, aristas, bbox, zonas e instalaciones. | Generado por `scripts/generar_mapa_bogota.py`. |
| `Panel-de-Emergencias-Pixel/data/bogota-localidades.geojson` | Polígonos de las 18 localidades urbanas usadas. | IDECA / Maurix Suárez, simplificado. |
| `Panel-de-Emergencias-Pixel/vendor/leaflet/` | Leaflet 1.9.4 (JS, CSS e imágenes). | Leaflet, licencia BSD-2. |

Fuentes originales:

- **Eje vial POT Bogotá D.C.** — Datos Abiertos Bogotá, Decreto 555 de 2021.
- **Localidades de Bogotá D.C.** — IDECA / Maurix Suárez (TopoJSON).
- **Teselas de OpenStreetMap** — opcionales, con atribución en el mapa.

El GeoJSON descargado del portal viene en el sistema local de Bogotá (ESRI:102232). El
script lo transforma a WGS84 con `pyproj`.

### Regenerar los datos

```powershell
python -m pip install pyproj
python scripts/generar_mapa_bogota.py
```

El script descarga las fuentes a `scripts/data/` (ignorado por Git), simplifica la red,
conecta las componentes aisladas y escribe `config/mapa.json`, el GeoJSON del panel y la
flota semilla. El resultado es reproducible y no depende de que el portal esté disponible
durante la demo: los archivos generados quedan versionados.

## 2. Zonas y departamentos

Cada localidad es una `ZonaCiudad` con polígono, centro, peso poblacional y los
departamentos que operan en ella:

| Departamento | Localidades |
|---|---|
| Bomberos | Suba, Engativá, Fontibón, Puente Aranda, Kennedy, Santa Fe, Tunjuelito, Los Mártires, Ciudad Bolívar |
| Policía | Usaquén, Chapinero, Santa Fe, Barrios Unidos, Teusaquillo, Los Mártires, Puente Aranda, La Candelaria |
| Ambulancia | Usaquén, Chapinero, Barrios Unidos, Teusaquillo, Kennedy, Engativá, Suba, Bosa, Rafael Uribe Uribe |
| Defensa Civil | San Cristóbal, Usme, Tunjuelito, Bosa, Antonio Nariño, Rafael Uribe Uribe, Ciudad Bolívar |

La asignación es operativa: una misma localidad puede tener varios organismos. El panel la
muestra en la leyenda y en el panel «Zonas».

## 3. Grafo y Dijkstra

`GrafoVial` es una lista de adyacencia dirigida y ponderada:

- Cada nodo tiene `lat`, `lng`, `x`, `y` (cuadrícula interna 0–1000) y `nombre`.
- Cada arista tiene `km`, `vel_max_kmh`, sentido y, opcionalmente, geometría.
- `definirZona(norte, sur, oeste, este)` permite convertir la cuadrícula a lat/lng y medir
  con Haversine.
- `dijkstra(origen, costoTiempoMin(velocidad))` minimiza el tiempo respetando el límite de
  velocidad de cada tramo.

La asignación de una unidad:

1. Engancha la emergencia al nodo vial más cercano (radio urbano de 800 m).
2. Engancha cada unidad libre de su departamento.
3. Corre Dijkstra desde cada unidad y descarta las que no tienen camino.
4. Elige la de menor tiempo total (llegada + resolución por efectividad).
5. Devuelve `ruta.puntos` (trazado lat/lng) y `eta_min` para que el panel pinte la
   polilínea.

Si ninguna unidad tiene ruta, la atención manual devuelve `409`; el **auto-despacho**
usa como último recurso la mejor unidad por distancia directa para que la crisis no quede
sin atender. En ese caso el panel dibuja una línea simple unidad → emergencia.

## 4. Simulación aleatoria

El simulador (`SimuladorEmergencias`) no modifica el estado directamente: construye el JSON
de un reporte y lo encola por el mismo camino que el panel.

- Elige una localidad ponderada por población.
- Elige un departamento que opere allí.
- Severidad ponderada: 1 crítica 5 %, 2 alta 15 %, 3 media 35 %, 4 baja 30 %, 5 informativa 15 %.
- Ubica la emergencia junto a una vía de la zona (para que Dijkstra siempre tenga enganche).
- Agrega apoyo de otro departamento en emergencias graves.

Endpoints:

| Método | Ruta | Uso |
|---|---|---|
| `POST` | `/api/simulacion/paso` | Genera `{cantidad}` emergencias (máx. 100). |
| `POST` | `/api/simulacion/iniciar` | Hilo de fondo cada `{intervalo_seg}` (5–3600). |
| `POST` | `/api/simulacion/detener` | Detiene el hilo. |
| `GET` | `/api/simulacion/estado` | Estado, generadas, emergencias y zonas. |
| `POST` | `/api/flota/regenerar` | 3 unidades por departamento en sus zonas. |
| `POST` | `/api/operaciones/inicializar` | Reinicia todo y siembra flota + emergencias. |
| `GET` | `/api/automatizacion/estado` | Despachos activos, en camino, atendiendo y resueltas. |
| `POST` | `/api/automatizacion/iniciar` / `detener` | Reanuda o pausa el auto-despacho. |
| `POST` | `/api/automatizacion/paso` | Avanza el reloj de atención manualmente. |

### Auto-despacho

El hilo de automatización recorre las emergencias pendientes por severidad:

1. Saca la emergencia de la cola del departamento.
2. Pide a `GestorRecursos` la unidad libre con menor ETA usando Dijkstra.
3. Registra `despacho.asignado` y expone `despachos` en `/api/colas`
   (`en_camino` / `atendiendo`, unidad y `restante_seg`).
4. Avanza el reloj (`MINUTOS_POR_SEGUNDO`, por defecto 1 minuto por segundo real) y
   **mueve la unidad por la ruta** (`actualizarPosiciones`), interpolando lat/lng según el
   progreso. El panel refresca las unidades cada 2 s mientras el auto-despacho está activo, anima el
   marcador con una transición CSS y dibuja la **ruta activa resaltada** (halo + línea
   punteada animada del color del departamento, con punto de destino). El popup muestra
   `en_camino` / `atendiendo`, emergencia asignada y segundos restantes.
5. Al terminar ruta + resolución, marca la atención, libera la unidad y registra
   `atencion.resuelta`.

La simulación inicial se controla con:

```env
SIMULACION_INICIAL=1
UNIDADES_POR_DEPARTAMENTO=3
EMERGENCIAS_INICIALES=10
AUTODESPACHO=1
MINUTOS_POR_SEGUNDO=1
```

## 5. Panel

- **Mapa** (`#/mapa`) usa Leaflet. Sin internet, las teselas de OSM no cargan pero las
  localidades, las calles, los marcadores y las rutas siguen visibles.
- **Ingreso** (`#/ingreso`) incluye un mini-mapa: al hacer clic se fija lat/lng, se calcula
  la localidad y se muestran sus departamentos.
- Los filtros de severidad y departamento actualizan marcadores sin recargar el mapa.
- El panel de simulación permite iniciar/detener, generar un lote, regenerar la flota y
  reiniciar la operación.

## 6. Atribución

- © OpenStreetMap contributors (ODbL) para las teselas.
- Datos Abiertos Bogotá / Secretaría Distrital de Planeación para el eje vial.
- IDECA para los polígonos de localidades.

La atribución aparece en la esquina del mapa y en este documento.

---

## 7. Uso de IA

El proyecto declara **≈ 80 % de asistencia de IA**. El desglose por componente está en
[DECLARACION_IA.md](DECLARACION_IA.md).
