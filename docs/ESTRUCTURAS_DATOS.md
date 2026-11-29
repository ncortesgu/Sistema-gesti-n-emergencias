# Estructuras de datos: qué se eligió, por qué y cómo se usa — v2.0

> **Versión 2.0 — noviembre de 2026.**
> Documento explicativo del proyecto **Sistema de Gestión de Emergencias (SGE)**.
> La práctica exige integrar al menos tres estructuras lineales (arreglos dinámicos, pilas,
> colas, colas circulares, colas con prioridad). El SGE usa las tres primeras y suma tres
> estructuras no lineales que resuelven problemas reales del mapa, las encuestas y la
> auditoría.

---

## 1. Resumen

| # | Estructura | Implementación | Dónde vive | Problema que resuelve |
|---|---|---|---|---|
| 1 | **Cola FIFO** | `std::queue` | `ProcesadorEmergencias` | Clasificar los reportes en el orden en que llegan. |
| 2 | **Cola con prioridad** | `std::priority_queue` | `GestorDepartamentos` | Atender primero la emergencia más grave de cada departamento. |
| 3 | **Arreglo dinámico** | `std::vector` | `ProcesadorEmergencias::procesarTodas` | Devolver el lote clasificado sin tamaño fijo. |
| 4 | **Árbol binario de búsqueda** | `ArbolEncuestas` | `include/service/ArbolEncuestas.h` | Encuestas ordenadas por `(calificación, id)`, rangos y extremos. |
| 5 | **Grafo ponderado dirigido** | `GrafoVial` + Dijkstra | `include/service/GrafoVial.h` | Ruta y ETA de la unidad por la red vial real. |
| 6 | **Base de datos relacional** | PostgreSQL 16 | `db/init/` + `Auditoria` | Estado operativo y auditoría append-only. |

```
Texto / Audio
     │
     ▼
(1) COLA FIFO  std::queue                 ProcesadorEmergencias.colaEntrada
     │ clasificar
     ▼
(2) COLA CON PRIORIDAD  std::priority_queue   GestorDepartamentos.departamentos
     │ atender
     ▼
(5) GRAFO VIAL + DIJKSTRA                 GrafoVial / GestorRecursos
     │ ruta, km y ETA
     ▼
(6) POSTGRESQL                            sge.* + auditoria.eventos
     ▲
(4) ABB DE ENCUESTAS                      ArbolEncuestas
```

---

## 2. (1) Cola FIFO para la entrada — `std::queue`

**Archivo:** `include/service/ProcesadorEmergencias.h` y `src/service/ProcesadorEmergencias.cpp`

`std::queue<T>` es el adaptador FIFO de la STL. Se apoya en `std::deque`, una lista de
bloques enlazados: encolar y desencolar son `O(1)` y no hay que reubicar elementos.

```cpp
std::queue<SolicitudEntrante> colaEntrada;
```

**Por qué:** un reporte debe clasificarse en el mismo orden en que la persona lo hizo. Si
primero entra un incendio con personas atrapadas y después un robo, el incendio se procesa
primero. Una pila (LIFO) invertiría ese orden y rompería la trazabilidad. Un arreglo
dinámico obligaría a administrar a mano el índice de cabeza y la compactación.

| Operación | Método | Costo |
|---|---|---|
| Encolar texto/audio | `encolarTexto`, `encolarAudio` | `O(1)` |
| Consultar pendientes | `pendientes` | `O(1)` |
| Procesar el siguiente | `procesarSiguiente` | `O(1)` |
| Procesar todo | `procesarTodas` | `O(n)` |

---

## 3. (2) Cola con prioridad por departamento — `std::priority_queue`

**Archivo:** `include/service/GestorDepartamentos.h` y `src/service/GestorDepartamentos.cpp`

```cpp
std::map<std::string, std::priority_queue<Usuario>> departamentos;
```

El `std::map` indexa una cola por departamento y el heap mantiene arriba la severidad más
baja. El comparador `Usuario::operator<` está invertido:

```cpp
bool Usuario::operator<(const Usuario& otro) const {
    return prioridad > otro.prioridad;  // 1 = crítica sale primero
}
```

**Por qué:** en una emergencia el orden de llegada importa menos que la gravedad. Una cola
FIFO dejaría al final una persona atrapada mientras atiende un aviso antiguo de baja
prioridad. Además, cada departamento tiene su propio heap: bomberos saturado no bloquea a
ambulancia. Reordenar un arreglo en cada inserción costaría `O(n)`; el heap lo hace en
`O(log n)`.

| Operación | Método | Costo |
|---|---|---|
| Registrar | `registrarUsuario` | `O(log n)` |
| Atender lo más urgente | `atenderSiguiente` | `O(log n)` |
| Atender un ID exacto | `atenderPorId` | `O(n log n)` (reconstruye el heap) |
| Listar en orden | `listarUsuarios` | `O(n log n)` |

---

## 4. (3) Arreglo dinámico en C++ — `std::vector`

**Archivo:** `include/service/ProcesadorEmergencias.h`

`procesarTodas()` devuelve `std::vector<Emergencia>`. El tamaño depende de cuántos reportes
haya en la cola y de cuántos falle el clasificador; el vector crece sin reservar de antemano
y acumula resultados y errores (`std::vector<std::string> &errores`) en la misma llamada.

También se usa `std::vector` en el grafo (lista de adyacencia) y en las rutas
(`Ruta::puntos`), donde el tamaño es variable.

---

## 5. (4) Árbol binario de búsqueda de encuestas — `ArbolEncuestas`

**Archivo:** `include/service/ArbolEncuestas.h` y `src/service/ArbolEncuestas.cpp`

Cada nodo guarda una `Encuesta`. La clave es compuesta: primero `calificacion` (1–5) y
desempata `id`. El recorrido **in-order** devuelve las encuestas ordenadas.

```cpp
struct NodoEncuesta {
    Encuesta dato;
    NodoEncuesta* izquierdo;
    NodoEncuesta* derecho;
};
```

**Por qué un ABB y no un arreglo ordenado:** insertar y eliminar mantienen el orden en
`O(h)` sin desplazar el resto; el rango `[min, max]` se poda y no recorre ramas fuera del
intervalo. El histograma y los extremos salen de operaciones naturales del árbol.

| Operación | Método | Costo |
|---|---|---|
| Insertar | `insertar` | `O(h)` |
| Buscar por calificación + ID | `buscar` | `O(h)` |
| Mínimo / máximo | `obtenerMinimo` / `obtenerMaximo` | `O(h)` |
| Listar ordenado | `obtenerOrdenadas` (in-order) | `O(n)` |
| Rango `[min, max]` | `buscarPorRango` | `O(h + k)` |
| Eliminar | `eliminar` | `O(h)` |

En el peor caso (árbol degenerado) `h = n`; con calificaciones de 1 a 5 y desempate por ID
el árbol se mantiene razonablemente balanceado.

La API vive en `src/ui/main_servidor.cpp` (`/api/encuestas...`) y el panel la dibuja en
`#/encuestas` (histograma, extremos, rangos y CRUD).

---

## 6. (5) Grafo vial y Dijkstra — `GrafoVial`

**Archivos:** `include/service/GrafoVial.h`, `src/service/GrafoVial.cpp`,
`config/mapa.json`

La red vial real de Bogotá se modela como **lista de adyacencia dirigida y ponderada**:

- `NodoVial`: intersección con `lat`, `lng`, `x`, `y`.
- `AristaVial`: destino, `km`, límite de velocidad y geometría.
- Una calle de doble sentido son dos aristas.

Dijkstra usa una cola de prioridad (`std::priority_queue`) y minimiza el **tiempo** para la
velocidad de cada unidad, respetando el límite de cada tramo.

**Por qué:** la distancia en línea recta no sirve en una ciudad; la ruta debe seguir las
vías y el sentido de circulación. El grafo permite además responder "¿qué unidad llega
antes?" con un costo real, y devolver el trazado para dibujarlo en Leaflet.

| Operación | Método | Costo |
|---|---|---|
| Camino mínimo desde un nodo | `dijkstra` | `O((V + E) log V)` |
| Nodo más cercano (Haversine) | `nodoMasCercano` | `O(V)` |
| Reconstruir ruta | `construirRuta` | `O(k)` |
| Asignar mejor unidad | `asignarUnidadVial` | `O(U · (V + E) log V)` |

Las zonas (`ZonasCiudad`) convierten lat/lng a la cuadrícula interna 0–1000 y resuelven
point-in-polygon para saber en qué localidad está una emergencia.

---

## 7. (6) PostgreSQL: estado + auditoría append-only

**Archivos:** `db/init/*.sql`, `include/service/Auditoria.h`,
`src/service/Auditoria.cpp`

PostgreSQL guarda el estado que el motor ya procesó y una tabla de auditoría que no se puede
editar:

- `sge.emergencias`, `sge.unidades`, `sge.encuestas`.
- `sge.atenciones` y `sge.ruta_puntos`: la asignación, el estado y el trazado, un punto por fila.
- `auditoria.eventos`: `actor`, `accion`, `modulo`, `referencia`, `severidad`,
  `descripcion` legible y hash SHA-256 encadenado.
- `auditoria.campos(evento_id, campo, valor)` y `auditoria.cambios(evento_id, campo,
  valor_anterior, valor_nuevo)`: detalle atómico, sin JSON.
- Triggers `AFTER INSERT/UPDATE/DELETE` convierten cada cambio en filas de `cambios`.
- Un trigger `BEFORE UPDATE/DELETE` rechaza modificaciones (append-only).
- Índices B-tree por fecha/acción/módulo; el detalle se busca por `campo`/`valor`.
- Vistas: `sge.vista_desempeno`, `sge.vista_satisfaccion_departamento`,
  `auditoria.vista_resumen`.

**Normalización:** el diseño cumple 1FN (valores atómicos, sin arreglos ni JSON),
2FN (claves compuestas en las tablas puente) y 3FN (las entidades se referencian por
clave, sin repetir nombres ni datos de otras tablas). Por eso la unidad y la ruta no se
guardan dentro de `emergencias`: viven en `atenciones` y `ruta_puntos`.

**Por qué:** el historial local del navegador no era auditable ni sobrevivía al equipo. La
base permite consultar "quién hizo qué y cuándo", reconstruir el estado al reiniciar y
exportar la evidencia. Los triggers garantizan que ningún cliente se salte el registro.

| Operación | Costo |
|---|---|
| Insertar evento | `O(1)` + índice |
| Consultar por fecha/acción/módulo | `O(log n + k)` |
| Buscar un campo de auditoría | `O(log n + k)` |
| Rehidratar estado al arrancar | `O(n)` |

Detalle completo: [`AUDITORIA.md`](AUDITORIA.md).

---

## 8. Complejidad y decisiones descartadas

| Operación | Estructura | Costo |
|---|---|---|
| Encolar reporte | Cola FIFO | `O(1)` |
| Procesar reporte | Cola FIFO | `O(1)` |
| Registrar en cola de prioridad | Heap | `O(log n)` |
| Atender lo más urgente | Heap | `O(log n)` |
| Insertar/buscar encuesta | ABB | `O(h)` |
| Rango de encuestas | ABB podado | `O(h + k)` |
| Ruta de una unidad | Dijkstra | `O((V + E) log V)` |
| Guardar/consultar auditoría | PostgreSQL | `O(log n + k)` |

| Estructura descartada | Motivo |
|---|---|
| **Pila (stack)** | El orden LIFO invierte la entrada; el reporte más antiguo quedaría al final. |
| **Cola circular** | La cola de entrada no tiene capacidad máxima definida; descartaría reportes. |
| **Arreglo ordenado para encuestas** | Insertar/eliminar costaría `O(n)` por desplazamiento. |
| **Matriz de adyacencia para el mapa** | 1.751 nodos → ~3 millones de celdas; la lista de adyacencia usa solo las ~2.016 aristas reales. |
| **Historial en `localStorage`** | No es auditable, no sobrevive al equipo y no se puede consultar por SQL. |

---

## 9. Referencias en el código

| Estructura | Ubicación |
|---|---|
| Cola FIFO | `include/service/ProcesadorEmergencias.h`, `src/service/ProcesadorEmergencias.cpp` |
| Cola con prioridad | `include/service/GestorDepartamentos.h`, `include/model/usuario.h` |
| Arreglo dinámico | `ProcesadorEmergencias::procesarTodas`, `Ruta::puntos`, `GrafoVial::nodos` |
| ABB | `include/service/ArbolEncuestas.h`, `src/service/ArbolEncuestas.cpp` |
| Grafo + Dijkstra | `include/service/GrafoVial.h`, `src/service/GrafoVial.cpp` |
| Zonas | `include/service/ZonasCiudad.h`, `src/service/ZonasCiudad.cpp` |
| Simulación | `include/service/SimuladorEmergencias.h` |
| PostgreSQL | `db/init/`, `src/service/Auditoria.cpp` |
| Panel | `Panel-de-Emergencias-Pixel/app.js` (`#/mapa`, `#/encuestas`, `#/auditoria`) |

Documentos relacionados: [Manual de usuario](MANUAL_USUARIO.md) · [Mapa](MAPA.md) ·
[Auditoría](AUDITORIA.md) · [README](../README.md) ·
[Guía técnica](../README_EMERGENCIAS.md)

---

## 10. Declaración de uso de IA

El equipo estima que aproximadamente el **80 % del proyecto** se desarrolló con asistencia
de IA. El detalle por componente y la justificación están en
[DECLARACION_IA.md](DECLARACION_IA.md).
