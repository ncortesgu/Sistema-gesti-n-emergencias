-- Vistas de lectura para el panel y para las consultas de la sustentación.

CREATE OR REPLACE VIEW sge.vista_emergencias AS
SELECT
    e.id,
    e.reporte_id,
    e.severidad,
    e.estado,
    e.origen,
    e.zona,
    e.lat,
    e.lng,
    e.x,
    e.y,
    e.simulada,
    e.unidad_id,
    e.eta_min,
    e.fecha,
    e.creada_en,
    e.datos,
    COALESCE(
        (
            SELECT jsonb_agg(
                       jsonb_build_object(
                           'departamento', d.departamento,
                           'atendida', d.atendida,
                           'atendida_en', d.atendida_en
                       )
                       ORDER BY d.departamento
                   )
              FROM sge.emergencia_departamentos d
             WHERE d.emergencia_id = e.id
        ),
        '[]'::jsonb
    ) AS departamentos
FROM sge.emergencias e;

-- Tiempos de respuesta por departamento: cuánto tarda en marcarse atendida una
-- emergencia desde que entró al sistema.
CREATE OR REPLACE VIEW sge.vista_desempeno AS
SELECT
    d.departamento,
    count(*)                                                        AS total,
    count(*) FILTER (WHERE d.atendida)                              AS atendidas,
    count(*) FILTER (WHERE NOT d.atendida)                          AS pendientes,
    round(avg(EXTRACT(EPOCH FROM (d.atendida_en - e.creada_en)) / 60.0)::numeric, 2)
                                                                    AS minutos_promedio,
    round(min(EXTRACT(EPOCH FROM (d.atendida_en - e.creada_en)) / 60.0)::numeric, 2)
                                                                    AS minutos_minimos,
    round(max(EXTRACT(EPOCH FROM (d.atendida_en - e.creada_en)) / 60.0)::numeric, 2)
                                                                    AS minutos_maximos,
    round(avg(e.eta_min)::numeric, 2)                               AS eta_promedio_min,
    round(avg(e.severidad)::numeric, 2)                             AS severidad_promedio
FROM sge.emergencia_departamentos d
JOIN sge.emergencias e ON e.id = d.emergencia_id
GROUP BY d.departamento
ORDER BY d.departamento;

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

-- Últimos eventos de auditoría con una lectura cómoda para la sustentación.
CREATE OR REPLACE VIEW auditoria.vista_eventos AS
SELECT
    id,
    ocurrido_en,
    actor,
    tipo,
    entidad,
    entidad_id,
    severidad,
    datos,
    cambios,
    left(hash, 12) AS hash_corto
FROM auditoria.eventos
ORDER BY id DESC;

-- Resumen de actividad por tipo de evento y día.
CREATE OR REPLACE VIEW auditoria.vista_resumen AS
SELECT
    date_trunc('day', ocurrido_en)::date AS dia,
    tipo,
    count(*)                              AS total,
    count(DISTINCT actor)                 AS actores
FROM auditoria.eventos
GROUP BY 1, 2
ORDER BY 1 DESC, 3 DESC;
