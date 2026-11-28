-- Registro de auditoría append-only.
--
-- Dos capas trabajan juntas:
--   1) El motor C++ inserta eventos de negocio (emergencia.creada, unidad.asignada...)
--      con el payload JSON completo.
--   2) Los triggers de esta base registran el cambio de cada fila (antes/después)
--      sin importar quién la modificó.
--
-- Cada evento se sella con SHA-256 encadenado al anterior: alterar o borrar una
-- fila rompe la cadena y el trigger lo impide.

CREATE TABLE IF NOT EXISTS auditoria.eventos (
    id          bigserial PRIMARY KEY,
    ocurrido_en timestamptz NOT NULL DEFAULT now(),
    actor       text NOT NULL DEFAULT 'core',
    tipo        text NOT NULL,
    entidad     text NOT NULL,
    entidad_id  text,
    severidad   smallint,
    datos       jsonb NOT NULL DEFAULT '{}'::jsonb,
    cambios     jsonb,
    hash_previo text,
    hash        text
);

CREATE INDEX IF NOT EXISTS idx_auditoria_fecha ON auditoria.eventos(ocurrido_en DESC);
CREATE INDEX IF NOT EXISTS idx_auditoria_tipo ON auditoria.eventos(tipo);
CREATE INDEX IF NOT EXISTS idx_auditoria_entidad ON auditoria.eventos(entidad, entidad_id);
CREATE INDEX IF NOT EXISTS idx_auditoria_actor ON auditoria.eventos(actor);
CREATE INDEX IF NOT EXISTS idx_auditoria_datos ON auditoria.eventos USING gin (datos jsonb_path_ops);

-- Sella la fila con el hash del evento anterior (cadena de integridad).
CREATE OR REPLACE FUNCTION auditoria.sellar_evento() RETURNS trigger
LANGUAGE plpgsql AS $$
DECLARE
    v_previo text;
BEGIN
    -- Serializa la inserción para que dos eventos concurrentes no lean el mismo
    -- hash anterior y rompan la cadena.
    PERFORM pg_advisory_xact_lock(748291);
    SELECT hash INTO v_previo
      FROM auditoria.eventos
     ORDER BY id DESC
     LIMIT 1;
    NEW.hash_previo := v_previo;
    NEW.hash := encode(
        digest(
            COALESCE(v_previo, '') || NEW.ocurrido_en::text || '|' || NEW.actor || '|' ||
            NEW.tipo || '|' || COALESCE(NEW.entidad_id, '') || '|' ||
            COALESCE(NEW.datos::text, ''),
            'sha256'
        ),
        'hex'
    );
    RETURN NEW;
END;
$$;

DROP TRIGGER IF EXISTS trg_auditoria_sellar ON auditoria.eventos;
CREATE TRIGGER trg_auditoria_sellar
BEFORE INSERT ON auditoria.eventos
FOR EACH ROW EXECUTE FUNCTION auditoria.sellar_evento();

-- La auditoría no se edita ni se borra.
CREATE OR REPLACE FUNCTION auditoria.prohibir_cambios() RETURNS trigger
LANGUAGE plpgsql AS $$
BEGIN
    RAISE EXCEPTION 'La auditoría es append-only: no se puede % en auditoria.eventos', TG_OP;
END;
$$;

DROP TRIGGER IF EXISTS trg_auditoria_append_only ON auditoria.eventos;
CREATE TRIGGER trg_auditoria_append_only
BEFORE UPDATE OR DELETE ON auditoria.eventos
FOR EACH ROW EXECUTE FUNCTION auditoria.prohibir_cambios();

-- Trigger genérico de cambio de fila. Registra NEW/OLD completos.
CREATE OR REPLACE FUNCTION auditoria.registrar_cambio() RETURNS trigger
LANGUAGE plpgsql AS $$
DECLARE
    v_antes   jsonb;
    v_despues jsonb;
    v_id      text;
BEGIN
    IF TG_OP <> 'INSERT' THEN
        v_antes := to_jsonb(OLD);
    END IF;
    IF TG_OP <> 'DELETE' THEN
        v_despues := to_jsonb(NEW);
    END IF;
    v_id := COALESCE(v_despues->>'id', v_antes->>'id',
                     v_despues->>'emergencia_id', v_antes->>'emergencia_id');
    INSERT INTO auditoria.eventos (actor, tipo, entidad, entidad_id, datos, cambios)
    VALUES (
        COALESCE(current_setting('sge.actor', true), 'core'),
        lower(TG_TABLE_NAME) || '.' || lower(TG_OP),
        TG_TABLE_NAME,
        v_id,
        COALESCE(v_despues, v_antes, '{}'::jsonb),
        jsonb_build_object('antes', v_antes, 'despues', v_despues)
    );
    RETURN COALESCE(NEW, OLD);
END;
$$;

DROP TRIGGER IF EXISTS trg_unidades_auditoria ON sge.unidades;
CREATE TRIGGER trg_unidades_auditoria
AFTER INSERT OR UPDATE OR DELETE ON sge.unidades
FOR EACH ROW EXECUTE FUNCTION auditoria.registrar_cambio();

DROP TRIGGER IF EXISTS trg_emergencias_auditoria ON sge.emergencias;
CREATE TRIGGER trg_emergencias_auditoria
AFTER INSERT OR UPDATE OR DELETE ON sge.emergencias
FOR EACH ROW EXECUTE FUNCTION auditoria.registrar_cambio();

DROP TRIGGER IF EXISTS trg_emergencia_departamentos_auditoria ON sge.emergencia_departamentos;
CREATE TRIGGER trg_emergencia_departamentos_auditoria
AFTER INSERT OR UPDATE OR DELETE ON sge.emergencia_departamentos
FOR EACH ROW EXECUTE FUNCTION auditoria.registrar_cambio();

DROP TRIGGER IF EXISTS trg_encuestas_auditoria ON sge.encuestas;
CREATE TRIGGER trg_encuestas_auditoria
AFTER INSERT OR UPDATE OR DELETE ON sge.encuestas
FOR EACH ROW EXECUTE FUNCTION auditoria.registrar_cambio();
