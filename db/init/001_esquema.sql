-- Esquema operativo del Sistema de Gestión de Emergencias.
--
-- Normalización:
--   * 1FN: no hay columnas con listas, arreglos ni JSON. Cada dato es atómico.
--   * 2FN: las tablas puente usan clave compuesta y sus atributos dependen de
--          toda la clave (por ejemplo, `atenciones` depende de emergencia +
--          departamento).
--   * 3FN: los datos de una unidad, una zona o un departamento no se repiten en
--          otras tablas; se referencian por su clave.

CREATE EXTENSION IF NOT EXISTS pgcrypto;

CREATE SCHEMA IF NOT EXISTS sge;
CREATE SCHEMA IF NOT EXISTS auditoria;

CREATE TABLE IF NOT EXISTS sge.unidades (
    id              text PRIMARY KEY,
    departamento    text NOT NULL,
    x               integer CHECK (x BETWEEN 0 AND 1000),
    y               integer CHECK (y BETWEEN 0 AND 1000),
    lat             double precision,
    lng             double precision,
    zona            text,
    efectividad     double precision NOT NULL DEFAULT 1.0,
    velocidad       double precision NOT NULL DEFAULT 30.0,
    estado          text NOT NULL DEFAULT 'disponible',
    actualizado_en  timestamptz NOT NULL DEFAULT now()
);

CREATE TABLE IF NOT EXISTS sge.emergencias (
    id              text PRIMARY KEY,
    reporte_id      text,
    texto           text NOT NULL,
    transcripcion   text,
    informe         text,
    justificacion   text,
    severidad       smallint NOT NULL CHECK (severidad BETWEEN 1 AND 5),
    confianza       double precision,
    origen          text NOT NULL DEFAULT 'panel',
    proveedor       text,
    modelo          text,
    zona            text,
    lat             double precision,
    lng             double precision,
    x               integer,
    y               integer,
    telefono        text,
    fecha           timestamptz,
    simulada        boolean NOT NULL DEFAULT false,
    creada_en       timestamptz NOT NULL DEFAULT now(),
    actualizada_en  timestamptz NOT NULL DEFAULT now()
);

-- Una fila por atención (emergencia + departamento). El estado, la unidad y
-- el tiempo dependen de la clave completa; la ruta se guarda en su propia tabla.
-- `pendiente` es una atención aún sin unidad; `en_camino`, `atendiendo`,
-- `resuelta` o `cancelada` describen su avance.
CREATE TABLE IF NOT EXISTS sge.atenciones (
    id              bigserial PRIMARY KEY,
    emergencia_id   text NOT NULL REFERENCES sge.emergencias(id) ON DELETE CASCADE,
    departamento    text NOT NULL,
    unidad_id       text,
    estado          text NOT NULL DEFAULT 'pendiente',
    eta_min         double precision,
    distancia_km    double precision,
    iniciada_en     timestamptz NOT NULL DEFAULT now(),
    finalizada_en   timestamptz,
    UNIQUE (emergencia_id, departamento)
);

-- Puntos ordenados de la ruta de una atención (sin listas dentro de una fila).
CREATE TABLE IF NOT EXISTS sge.ruta_puntos (
    atencion_id     bigint NOT NULL REFERENCES sge.atenciones(id) ON DELETE CASCADE,
    orden           integer NOT NULL,
    lat             double precision NOT NULL,
    lng             double precision NOT NULL,
    PRIMARY KEY (atencion_id, orden)
);

CREATE TABLE IF NOT EXISTS sge.encuestas (
    id              text PRIMARY KEY,
    emergencia_id   text,
    telefono        text,
    departamento    text NOT NULL,
    calificacion    smallint NOT NULL CHECK (calificacion BETWEEN 1 AND 5),
    comentario      text,
    creada_en       timestamptz NOT NULL DEFAULT now()
);

CREATE TABLE IF NOT EXISTS sge.simulaciones (
    id                  bigserial PRIMARY KEY,
    intervalo_segundos  integer,
    iniciada_en         timestamptz NOT NULL DEFAULT now(),
    detenida_en         timestamptz,
    generadas           integer NOT NULL DEFAULT 0,
    activa              boolean NOT NULL DEFAULT true
);

CREATE INDEX IF NOT EXISTS idx_unidades_departamento ON sge.unidades(departamento);
CREATE INDEX IF NOT EXISTS idx_unidades_estado ON sge.unidades(estado);
CREATE INDEX IF NOT EXISTS idx_emergencias_severidad ON sge.emergencias(severidad);
CREATE INDEX IF NOT EXISTS idx_emergencias_fecha ON sge.emergencias(fecha DESC);
CREATE INDEX IF NOT EXISTS idx_emergencias_zona ON sge.emergencias(zona);
CREATE INDEX IF NOT EXISTS idx_atenciones_estado ON sge.atenciones(estado);
CREATE INDEX IF NOT EXISTS idx_encuestas_calificacion ON sge.encuestas(calificacion);
