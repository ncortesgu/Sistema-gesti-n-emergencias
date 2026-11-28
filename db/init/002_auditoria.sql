-- Registro de auditoría normalizado y legible.
--
-- No se guardan JSON ni listas: cada evento tiene datos escalares y, si hace
-- falta detalle, filas atómicas en `campos` (valor nuevo) y `cambios`
-- (valor anterior / valor nuevo). Así se cumple 1FN, 2FN y 3FN.
--
-- La tabla es append-only y cada fila se sella con SHA-256 encadenado.

CREATE TABLE IF NOT EXISTS auditoria.eventos (
    id          bigserial PRIMARY KEY,
    ocurrido_en timestamptz NOT NULL DEFAULT now(),
    actor       text NOT NULL DEFAULT 'sistema',
    accion      text NOT NULL,
    modulo      text NOT NULL,
    referencia  text,
    severidad   smallint,
    descripcion text NOT NULL,
    hash_previo text,
    hash        text
);

-- Detalle escalar del evento: un renglón por campo.
CREATE TABLE IF NOT EXISTS auditoria.campos (
    evento_id   bigint NOT NULL REFERENCES auditoria.eventos(id) ON DELETE CASCADE,
    campo       text NOT NULL,
    valor       text,
    PRIMARY KEY (evento_id, campo)
);

-- Cambios de una fila: un renglón por columna afectada.
CREATE TABLE IF NOT EXISTS auditoria.cambios (
    evento_id       bigint NOT NULL REFERENCES auditoria.eventos(id) ON DELETE CASCADE,
    campo           text NOT NULL,
    valor_anterior  text,
    valor_nuevo     text,
    PRIMARY KEY (evento_id, campo)
);

CREATE INDEX IF NOT EXISTS idx_auditoria_fecha ON auditoria.eventos(ocurrido_en DESC);
CREATE INDEX IF NOT EXISTS idx_auditoria_accion ON auditoria.eventos(accion);
CREATE INDEX IF NOT EXISTS idx_auditoria_modulo ON auditoria.eventos(modulo, referencia);
CREATE INDEX IF NOT EXISTS idx_auditoria_actor ON auditoria.eventos(actor);
CREATE INDEX IF NOT EXISTS idx_auditoria_campos ON auditoria.campos(campo, valor);

-- Sella la fila con el hash del evento anterior.
CREATE OR REPLACE FUNCTION auditoria.sellar_evento() RETURNS trigger
LANGUAGE plpgsql AS $$
DECLARE
    v_previo text;
BEGIN
    PERFORM pg_advisory_xact_lock(748291);
    SELECT hash INTO v_previo
      FROM auditoria.eventos
     ORDER BY id DESC
     LIMIT 1;
    NEW.hash_previo := v_previo;
    NEW.hash := encode(
        digest(
            COALESCE(v_previo, '') || NEW.ocurrido_en::text || '|' || NEW.actor ||
            '|' || NEW.accion || '|' || NEW.modulo || '|' ||
            COALESCE(NEW.referencia, '') || '|' || NEW.descripcion,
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

-- Trigger genérico de cambio de fila. Guarda una descripción natural y una
-- fila por cada columna modificada, sin JSON.
CREATE OR REPLACE FUNCTION auditoria.registrar_cambio() RETURNS trigger
LANGUAGE plpgsql AS $$
DECLARE
    v_antes   jsonb;
    v_despues jsonb;
    v_id      text;
    v_evento  bigint;
    v_accion  text;
    v_texto   text;
    v_campo   text;
BEGIN
    IF TG_OP <> 'INSERT' THEN
        v_antes := to_jsonb(OLD);
    END IF;
    IF TG_OP <> 'DELETE' THEN
        v_despues := to_jsonb(NEW);
    END IF;
    IF TG_TABLE_NAME IN ('atenciones', 'emergencia_departamentos') THEN
        v_id := COALESCE(v_despues->>'emergencia_id', v_antes->>'emergencia_id');
    ELSE
        v_id := COALESCE(v_despues->>'id', v_antes->>'id',
                         v_despues->>'emergencia_id', v_antes->>'emergencia_id');
    END IF;

    IF TG_OP = 'INSERT' THEN
        v_accion := 'crear';
        v_texto := 'Se creó';
    ELSIF TG_OP = 'UPDATE' THEN
        v_accion := 'actualizar';
        v_texto := 'Se actualizó';
    ELSE
        v_accion := 'eliminar';
        v_texto := 'Se eliminó';
    END IF;

    IF TG_TABLE_NAME = 'emergencias' THEN
        v_texto := v_texto || ' la emergencia ' || COALESCE(v_id, 'sin identificador');
    ELSIF TG_TABLE_NAME = 'unidades' THEN
        v_texto := v_texto || ' la unidad ' || COALESCE(v_id, 'sin identificador');
    ELSIF TG_TABLE_NAME = 'encuestas' THEN
        v_texto := v_texto || ' la encuesta ' || COALESCE(v_id, 'sin identificador');
    ELSIF TG_TABLE_NAME = 'atenciones' THEN
        v_texto := v_texto || ' la atención de la emergencia ' ||
                   COALESCE(v_id, 'sin identificador') || ' en ' ||
                   COALESCE(v_despues->>'departamento', v_antes->>'departamento', 'su departamento');
    ELSIF TG_TABLE_NAME = 'emergencia_departamentos' THEN
        v_texto := v_texto || ' el estado de la emergencia ' ||
                   COALESCE(v_id, 'sin identificador') || ' en ' ||
                   COALESCE(v_despues->>'departamento', v_antes->>'departamento', 'su departamento');
    ELSE
        v_texto := v_texto || ' un registro de ' || TG_TABLE_NAME;
    END IF;
    v_texto := v_texto || '.';

    INSERT INTO auditoria.eventos (actor, accion, modulo, referencia, descripcion)
    VALUES (COALESCE(current_setting('sge.actor', true), 'sistema'),
            v_accion, TG_TABLE_NAME, v_id, v_texto)
    RETURNING id INTO v_evento;

    FOR v_campo IN
        SELECT jsonb_object_keys(COALESCE(v_despues, '{}'::jsonb))
        UNION
        SELECT jsonb_object_keys(COALESCE(v_antes, '{}'::jsonb))
    LOOP
        IF COALESCE(v_antes->>v_campo, '') IS DISTINCT FROM
           COALESCE(v_despues->>v_campo, '') THEN
            INSERT INTO auditoria.cambios
                (evento_id, campo, valor_anterior, valor_nuevo)
            VALUES (v_evento, v_campo, v_antes->>v_campo, v_despues->>v_campo);
        END IF;
    END LOOP;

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

DROP TRIGGER IF EXISTS trg_atenciones_auditoria ON sge.atenciones;
CREATE TRIGGER trg_atenciones_auditoria
AFTER INSERT OR UPDATE OR DELETE ON sge.atenciones
FOR EACH ROW EXECUTE FUNCTION auditoria.registrar_cambio();

-- `sge.ruta_puntos` es en sí mismo el detalle histórico de la ruta; no se
-- duplica un evento por cada punto en la auditoría.

DROP TRIGGER IF EXISTS trg_encuestas_auditoria ON sge.encuestas;
CREATE TRIGGER trg_encuestas_auditoria
AFTER INSERT OR UPDATE OR DELETE ON sge.encuestas
FOR EACH ROW EXECUTE FUNCTION auditoria.registrar_cambio();
