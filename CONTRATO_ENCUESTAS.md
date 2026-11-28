# Guía de Integración UI — Módulo de Encuestas de Satisfacción (ABB)

## 1. Backend C++ (YA IMPLEMENTADO Y COMPILADO)
El Árbol Binario de Búsqueda (`ArbolEncuestas`, clave compuesta `(calificacion, id)`) y el generador sintético (`GeneradorEncuestas`) ya están integrados en `src/ui/main_servidor.cpp` (puerto `9000`). **No modificar los archivos `.h` ni `.cpp` de C++.**

### Endpoints JSON disponibles:
1. **`GET /api/encuestas`** -> Estado completo del ABB:
   - `total`: número de nodos.
   - `histograma`: `{"1": n, "2": n, "3": n, "4": n, "5": n}`.
   - `minimo`: objeto encuesta con menor calificación (`O(h)`).
   - `maximo`: objeto encuesta con mayor calificación (`O(h)`).
   - `encuestas`: arreglo ordenado `in-order`. Campos de cada encuesta:
     `{ "id": "ENC-1001", "telefonoUsuario": "3101234567", "departamento": "bomberos", "calificacion": 5, "comentario": "..." }`.
2. **`GET /api/encuestas/rango?min=1&max=2`** -> Búsqueda podada `O(h + k)`. Devuelve `{ "min", "max", "total", "encuestas": [...] }`.
3. **`POST /api/encuestas`** -> Inserta nodo `O(h)`. Body: `{ "telefonoUsuario": "3001234567", "departamento": "bomberos", "calificacion": 5, "comentario": "..." }`.
4. **`POST /api/encuestas/regenerar`** -> Limpia el ABB y genera `N` encuestas aleatorias. Body: `{ "cantidad": 25 }`.
5. **`DELETE /api/encuestas/{id}`** (opcional `?calificacion=5`) -> Elimina nodo del ABB `O(h)`.

*(Nota de red: Si el gateway Python en puerto `8100` hace proxy al motor C++ en `9000`, reenviar `/api/encuestas` y `/api/encuestas/*` al puerto `9000`).*

---

## 2. Qué construir en el Frontend (`Panel-de-Emergencias-Pixel`)
Manteniendo la estética **Pixel / Retro-Tactical** (`#050505`, bordes nítidos, clases `.panel`, `.page-head`, `.queue-row`, `.btn`, `.badge`), agregar la pestaña **"Encuestas"** (`#/encuestas`) con:
1. **Gráfica de Histograma (Barras Verticales hacia arriba):** 5 rectángulos verticales (`1 ★` a `5 ★`) que crecen hacia arriba según `histograma`, con su conteo numérico encima y colores por calificación (`1★` rojo, `2★` naranja, `3★` amarillo, `4★` azul, `5★` verde).
2. **Tarjetas de Extremos del ABB (`Mínimo` y `Máximo`):** Mostrar la peor (`minimo`) y mejor (`maximo`) calificación del árbol.
3. **Filtro Dinámico por Rango `[min, max]`:** Botones rápidos (`Todas 1-5★`, `Críticas 1-2★`, `Regulares 3★`, `Positivas 4-5★`) + selectores `min` y `max` conectados a `GET /api/encuestas/rango`.
4. **CRUD Rápido en el Árbol:** Formulario para insertar encuesta (`POST /api/encuestas`), botón **"Generar muestras"** (`POST /api/encuestas/regenerar`) y listado con botón **"Eliminar"** (`DELETE /api/encuestas/{id}`).