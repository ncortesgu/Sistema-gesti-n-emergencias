# Auditoría en PostgreSQL (normalizada) — v2.0

> **Versión 2.0 — noviembre de 2026.**
> El historial local se reemplazó por un registro en PostgreSQL. El diseño está
**normalizado hasta 3FN** y el texto de cada evento está escrito en lenguaje natural.

## 1. Por qué cumple 1FN, 2FN y 3FN

| Forma normal | Cómo se cumple |
|---|---|
| **1FN** | Ninguna tabla guarda listas, arreglos ni JSON. Cada columna tiene un valor atómico. Los departamentos, las atenciones y los puntos de la ruta van en tablas propias, una fila por valor. |
| **2FN** | Las tablas puente usan clave compuesta y todos sus atributos dependen de la clave completa: `atenciones(emergencia_id, departamento)` y `ruta_puntos(atencion_id, orden)`. |
| **3FN** | No hay dependencias transitivas: una unidad no repite el nombre de su departamento, una emergencia no repite el nombre de la zona y una atención no repite el texto de la emergencia. Se usan claves foráneas. |

El detalle del evento se guarda en filas atómicas:

- `auditoria.campos(evento_id, campo, valor)` → un renglón por dato.
- `auditoria.cambios(evento_id, campo, valor_anterior, valor_nuevo)` → un renglón por columna modificada.

No existe `datos jsonb` ni `cambios jsonb` en ninguna tabla.

## 2. Tablas

```
sge.unidades
sge.emergencias
sge.atenciones     (emergencia_id, departamento, unidad, estado, eta)
sge.ruta_puntos    (atencion_id, orden, lat, lng)
sge.encuestas
sge.simulaciones

auditoria.eventos
auditoria.campos
auditoria.cambios
```

- `sge.emergencias` no guarda la ruta ni la unidad asignada: eso vive en
  `sge.atenciones` y `sge.ruta_puntos`.
- `sge.atenciones` tiene una fila por emergencia + departamento y una clave única.
- `sge.ruta_puntos` guarda el trazado ordenado, un punto por fila.
- `auditoria.eventos` guarda `actor`, `accion`, `modulo`, `referencia`, `severidad` y
  `descripcion` (texto legible).

## 3. Lenguaje natural

Cada evento tiene una descripción pensada para leerse sin interpretar códigos:

```text
Se registró la emergencia EMG-1001 con severidad 1 en Kennedy.
Se asignó la unidad AMB-01 a la emergencia EMG-1001 para bomberos.
La unidad AMB-01 terminó de atender la emergencia EMG-1001 en bomberos.
Se actualizó un registro en unidades.
```

El panel muestra primero la descripción y debajo la acción técnica. En el detalle se
ven los campos cambiados como una tabla **Campo / Antes / Después**, no como JSON.

## 4. Integridad

- `auditoria.eventos` es **append-only**: un trigger rechaza `UPDATE` y `DELETE`.
- Cada evento se sella con SHA-256 encadenado al anterior.
- Los triggers `auditoria.registrar_cambio()` convierten el cambio de una fila en
  filas atómicas de `auditoria.cambios`.
- Los eventos de negocio del motor C++ se guardan en `auditoria.campos`.

Verificar la cadena:

```sql
SELECT id, left(hash_previo, 12) AS previo, left(hash, 12) AS hash
FROM auditoria.eventos
ORDER BY id;
```

## 5. API

| Método | Ruta | Uso |
|---|---|---|
| `GET` | `/api/auditoria?tipo=&entidad=&entidad_id=&q=&limite=&desplazamiento=` | Lista paginada. |
| `GET` | `/api/auditoria/resumen` | Total, último evento y conteo por acción. |
| `GET` | `/api/auditoria/export.csv` | Exporta hasta 5000 eventos con filtros. |

La API devuelve `datos` y `cambios` como objetos armados **en la consulta** a partir de
`campos` y `cambios`; no se guardan como JSON.

## 6. Consultas útiles

```sql
-- Últimos eventos en lenguaje natural
SELECT ocurrido_en, actor, descripcion
FROM auditoria.eventos
ORDER BY id DESC
LIMIT 20;

-- Detalle atómico de un evento
SELECT campo, valor
FROM auditoria.campos
WHERE evento_id = 1250
ORDER BY campo;

-- Cambios antes/después de una tabla
SELECT evento_id, campo, valor_anterior, valor_nuevo
FROM auditoria.cambios
WHERE campo = 'estado'
ORDER BY evento_id DESC
LIMIT 20;

-- Desempeño por departamento
SELECT * FROM sge.vista_desempeno;

-- Satisfacción promedio
SELECT * FROM sge.vista_satisfaccion_departamento;
```

## 7. Persistencia y reinicio

Al arrancar, el motor:

1. Marca como `interrumpida` cualquier atención que quedó a medias.
2. Carga unidades y emergencias desde las tablas normalizadas.
3. Reconstruye el objeto de trabajo (incluida la ruta desde `sge.ruta_puntos`).
4. Inicia el auto-despacho, que vuelve a asignar lo pendiente.

El esquema se crea con `db/init/001_esquema.sql`, `002_auditoria.sql` y
`003_vistas.sql`. Para reiniciar desde cero:

```powershell
docker compose down -v
docker compose up -d postgres core
```

---

## 8. Declaración de uso de IA

La estimación global del proyecto es **≈ 80 % con asistencia de IA**. El desglose y la
metodología están en [DECLARACION_IA.md](DECLARACION_IA.md).
