# Auditoría en PostgreSQL

El historial local del navegador (`localStorage`) se reemplazó por un registro de
auditoría **append-only** en PostgreSQL. El motor C++ es la fuente de verdad: guarda el
estado operativo y escribe eventos de negocio; la base completa cada cambio con triggers.

## 1. Por qué PostgreSQL

- **Integridad transaccional**: una emergencia, sus departamentos y su atención se guardan
  juntos o no se guardan.
- **Triggers**: cualquier `INSERT`, `UPDATE` o `DELETE` queda auditado, incluso si lo hace
  otro cliente y no el panel.
- **JSONB**: el payload completo de cada evento se conserva y se puede consultar con GIN.
- **Vistas SQL**: el desempeño por departamento y la satisfacción se explican con una
  consulta, sin recalcular en el frontend.

## 2. Servicios y variables

`docker-compose.yml` levanta `postgres:16-alpine` con:

| Variable | Defecto | Uso |
|---|---|---|
| `POSTGRES_DB` | `sge` | Base de datos. |
| `POSTGRES_USER` | `sge` | Usuario. |
| `POSTGRES_PASSWORD` | `sge` | Contraseña (cámbiela fuera de la demo). |
| `POSTGRES_PUERTO` | `5432` | Puerto publicado en el host. |
| `DATABASE_URL` | `postgresql://sge:sge@postgres:5432/sge` | Cadena que usa el motor C++. |

Los scripts de `db/init/` se ejecutan automáticamente la primera vez que se crea el
volumen `pgdata`:

| Archivo | Contenido |
|---|---|
| `001_esquema.sql` | Tablas operativas e índices. |
| `002_auditoria.sql` | Tabla y triggers de auditoría, hash encadenado, append-only. |
| `003_vistas.sql` | Vistas de consulta y resumen. |

Para reiniciar la base desde cero:

```powershell
docker compose down -v
docker compose up -d postgres core
```

> `down -v` borra el volumen `pgdata`: se pierde el estado y la auditoría.

## 3. Esquema operativo

```
sge.emergencias ──< sge.emergencia_departamentos
sge.unidades
sge.encuestas
sge.simulaciones
auditoria.eventos   (append-only)
```

- `sge.emergencias` guarda la fila normalizada y `datos jsonb` con el JSON exacto que
  devuelve la API (incluye ruta, ETA, atenciones y zona).
- `sge.emergencia_departamentos` registra el estado de atención por departamento.
- `sge.unidades` conserva posición, efectividad, velocidad, zona y estado.
- `sge.encuestas` refleja el ABB de satisfacción para que sobreviva a un reinicio.
- `sge.simulaciones` deja espacio para métricas de cada corrida.

## 4. Auditoría append-only

`auditoria.eventos` tiene:

| Columna | Tipo | Uso |
|---|---|---|
| `id` | `bigserial` | Orden cronológico. |
| `ocurrido_en` | `timestamptz` | Fecha del evento. |
| `actor` | `text` | `panel`, `core`, `simulacion`… |
| `tipo` | `text` | `emergencia.creada`, `emergencias.update`, `unidad.asignada`… |
| `entidad` / `entidad_id` | `text` | Tabla y clave afectada. |
| `severidad` | `smallint` | Copia de la severidad cuando aplica. |
| `datos` | `jsonb` | Payload completo. |
| `cambios` | `jsonb` | `{"antes": ..., "despues": ...}` en triggers. |
| `hash_previo` / `hash` | `text` | Cadena SHA-256 de integridad. |

Dos capas generan eventos:

1. **C++**: `Auditoria::registrar(...)` escribe acciones con su significado de negocio.
2. **Triggers**: `auditoria.registrar_cambio()` copia `to_jsonb(NEW/OLD)` de las tablas
   `sge.*`. Así también se auditan cambios hechos con `psql`.

El trigger `auditoria.sellar_evento()` calcula el hash del evento anterior y el propio,
usando un `pg_advisory_xact_lock` para serializar inserciones concurrentes. El trigger
`auditoria.prohibir_cambios()` rechaza cualquier `UPDATE` o `DELETE`:

```sql
UPDATE auditoria.eventos SET actor = 'otro' WHERE id = 1;
-- ERROR: La auditoría es append-only: no se puede UPDATE en auditoria.eventos
```

Verificar la cadena:

```sql
SELECT id, left(hash_previo, 12) AS previo, left(hash, 12) AS hash
FROM auditoria.eventos
ORDER BY id;
```

## 5. API de auditoría

| Método | Ruta | Uso |
|---|---|---|
| `GET` | `/api/auditoria?tipo=&entidad=&entidad_id=&q=&limite=&desplazamiento=` | Lista paginada. |
| `GET` | `/api/auditoria/resumen` | Total, último evento y conteo por tipo. |
| `GET` | `/api/auditoria/export.csv` | Exporta hasta 5000 eventos con los filtros. |

Ejemplos:

```powershell
curl.exe "http://127.0.0.1:8100/api/auditoria?tipo=emergencia&limite=20"
curl.exe "http://127.0.0.1:8100/api/auditoria?entidad_id=EMG-1001"
curl.exe -o auditoria.csv "http://127.0.0.1:8100/api/auditoria/export.csv"
```

El panel usa estos endpoints en **Auditoría** (`#/auditoria`): filtros, paginación, detalle
JSON y exportación. No guarda nada en el navegador.

## 6. Persistencia y rehidratación

Al arrancar, el motor:

1. Configura la conexión con `DATABASE_URL` (si falta, sigue en modo degradado).
2. Carga unidades y emergencias desde `sge.*`.
3. Si no hay estado, crea flota y emergencias al azar (`SIMULACION_INICIAL=1`).
4. Carga las encuestas del ABB desde `sge.encuestas`.

Si PostgreSQL no está disponible, el panel sigue funcionando con el estado en memoria y
`/salud` muestra `auditoria.conectada: false`. No se pierde la demo; solo no hay registro
persistente.

## 7. Consultas para la sustentación

```sql
-- Emergencias por zona y severidad
SELECT zona, severidad, count(*) FROM sge.emergencias
GROUP BY zona, severidad ORDER BY zona, severidad;

-- Tiempo medio de atención por departamento
SELECT * FROM sge.vista_desempeno;

-- Satisfacción promedio por departamento
SELECT * FROM sge.vista_satisfaccion_departamento;

-- Eventos de una emergencia concreta
SELECT ocurrido_en, actor, tipo, left(datos::text, 80)
FROM auditoria.eventos WHERE entidad_id = 'EMG-1001' ORDER BY id;

-- Actividad por día y tipo
SELECT * FROM auditoria.vista_resumen;
```

## 8. Seguridad

La auditoría es de solo lectura desde la aplicación. En producción se recomienda:

- Usuario de aplicación con permisos de `INSERT`/`SELECT` y sin `UPDATE`/`DELETE` sobre
  `auditoria.eventos`.
- Respaldos con `pg_dump` y retención por particiones mensuales.
- No publicar el puerto 5432 fuera de la red interna.
