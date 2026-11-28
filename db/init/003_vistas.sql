-- Vistas de lectura. Toda la información sale de las tablas normalizadas.

CREATE OR REPLACE VIEW sge.vista_emergencias AS
SELECT
    e.id,
    e.reporte_id,
    e.texto,
    e.severidad,
    CASE
        WHEN NOT EXISTS (
            SELECT 1 FROM sge.atenciones a
             WHERE a.emergencia_id = e.id AND a.estado <> 'resuelta'
        ) AND EXISTS (
            SELECT 1 FROM sge.atenciones a WHERE a.emergencia_id = e.id
        ) THEN 'atendida'
        ELSE 'pendiente'
    END AS estado,
    e.origen,
    e.zona,
    e.lat,
    e.lng,
    e.x,
    e.y,
    e.simulada,
    e.fecha,
    e.creada_en,
    COALESCE(
        (
            SELECT string_agg(
                       a.departamento || ': ' || a.estado,
                       ', ' ORDER BY a.departamento
                   )
              FROM sge.atenciones a
             WHERE a.emergencia_id = e.id
        ),
        ''
    ) AS atenciones,
    (
        SELECT a.unidad_id
          FROM sge.atenciones a
         WHERE a.emergencia_id = e.id
         ORDER BY a.iniciada_en DESC
         LIMIT 1
    ) AS unidad,
    (
        SELECT a.eta_min
          FROM sge.atenciones a
         WHERE a.emergencia_id = e.id
         ORDER BY a.iniciada_en DESC
         LIMIT 1
    ) AS eta_min
FROM sge.emergencias e;

-- Tiempos de respuesta por departamento.
CREATE OR REPLACE VIEW sge.vista_desempeno AS
SELECT
    a.departamento,
    count(*)                                                        AS total,
    count(*) FILTER (WHERE a.estado = 'resuelta')                   AS atendidas,
    count(*) FILTER (WHERE a.estado <> 'resuelta')                  AS pendientes,
    round(avg(EXTRACT(EPOCH FROM (a.finalizada_en - e.creada_en)) / 60.0)::numeric, 2)
                                                                    AS minutos_promedio,
    round(min(EXTRACT(EPOCH FROM (a.finalizada_en - e.creada_en)) / 60.0)::numeric, 2)
                                                                    AS minutos_minimos,
    round(max(EXTRACT(EPOCH FROM (a.finalizada_en - e.creada_en)) / 60.0)::numeric, 2)
                                                                    AS minutos_maximos,
    round(avg(a.eta_min)::numeric, 2)                               AS eta_promedio_min,
    round(avg(e.severidad)::numeric, 2)                             AS severidad_promedio
FROM sge.atenciones a
JOIN sge.emergencias e ON e.id = a.emergencia_id
GROUP BY a.departamento
ORDER BY a.departamento;

-- Satisfacción (ABB) por departamento y calificación.
CREATE OR REPLACE VIEW sge.vista_satisfaccion AS
SELECT
    departamento,
    calificacion,
    count(*) AS total
FROM sge.encuestas
GROUP BY departamento, calificacion
ORDER BY departamento, calificacion;

CREATE OR REPLACE VIEW sge.vista_satisfaccion_departamento AS
SELECT
    departamento,
    count(*)                                      AS total,
    round(avg(calificacion)::numeric, 2)          AS promedio,
    count(*) FILTER (WHERE calificacion <= 2)     AS criticas,
    count(*) FILTER (WHERE calificacion >= 4)     AS positivas
FROM sge.encuestas
GROUP BY departamento
ORDER BY promedio DESC;

-- Últimos eventos de auditoría en lenguaje natural.
CREATE OR REPLACE VIEW auditoria.vista_eventos AS
SELECT
    id,
    ocurrido_en,
    actor,
    accion,
    modulo,
    referencia,
    severidad,
    descripcion,
    left(hash, 12) AS hash_corto
FROM auditoria.eventos
ORDER BY id DESC;

CREATE OR REPLACE VIEW auditoria.vista_resumen AS
SELECT
    date_trunc('day', ocurrido_en)::date AS dia,
    accion,
    count(*)                              AS total,
    count(DISTINCT actor)                 AS actores
FROM auditoria.eventos
GROUP BY 1, 2
ORDER BY 1 DESC, 3 DESC;
