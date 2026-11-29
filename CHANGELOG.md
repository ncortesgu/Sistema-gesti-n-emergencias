# Historial de versiones

## v2.0 — noviembre de 2026

- Mapa real de Bogotá D.C. con localidades y red vial de Datos Abiertos.
- Asignación de unidades por calles con Dijkstra, ruta y ETA.
- Auto-despacho y auto-resolución; las unidades se mueven por la ruta y se ven activas
  (`en_camino` / `atendiendo`).
- Rutas activas resaltadas en el mapa (halo, color por departamento, guiones animados y
  punto de destino).
- Simulador de emergencias por localidad y control de flota desde el panel.
- Encuestas de satisfacción con árbol binario de búsqueda (ABB), histograma y rangos.
- Auditoría en PostgreSQL **normalizada hasta 3FN**, con descripciones en lenguaje natural.
- Búsqueda de auditoría por ID o referencia parcial (`EMG-1001`, `AMB-01`, `ENC-1001`).
- Detalle de auditoría como tabla **Campo / Antes / Después**.
- Persistencia y rehidratación de emergencias, atenciones, rutas y encuestas.
- Docker Compose con PostgreSQL, motor C++, Whisper y clasificador.
- Documentación v2.0 y declaración de uso de IA.

## v1.0 — versión inicial

- Clasificador de texto y audio (Laya, Jev y reglas).
- Cola FIFO de entrada y colas con prioridad por departamento.
- Panel web básico con ingreso, colas, mapa X/Y e historial local.
- Consola C++ y API del motor.
