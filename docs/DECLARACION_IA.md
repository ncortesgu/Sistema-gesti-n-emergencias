# Declaración de uso de inteligencia artificial

**Proyecto:** Sistema de Gestión de Emergencias (SGE) — versión 2.0  
**Entrega:** trabajo de estructuras de datos  
**Fecha:** noviembre de 2026

## 1. Porcentaje declarado

**El equipo estima que aproximadamente el 80 % del proyecto fue desarrollado con asistencia
de herramientas de inteligencia artificial.**

El porcentaje se calculó por volumen de código, documentación y tiempo de trabajo. No se
usó IA para ocultar decisiones de diseño: las estructuras, el modelo de datos y la
integración fueron revisados y probados por el equipo.

## 2. Distribución por componente

| Componente | IA estimada | Trabajo humano principal |
|---|---:|---|
| Modelo de dominio C++ (`src/model/`) | 75 % | Definir entidades, relaciones y prioridades |
| Servicios C++ (`src/service/`) | 85 % | Integrar colas, grafo, auto-despacho y corregir errores |
| Clasificador Python (`servicios/clasificador/`) | 85 % | Ajustar prompts, reglas, guardarraíles y pruebas |
| Panel web y Leaflet (`Panel-de-Emergencias-Pixel/`) | 85 % | Validar usabilidad, accesibilidad y diseño |
| PostgreSQL, triggers y auditoría | 85 % | Revisar normalización 1FN/2FN/3FN y consultas |
| Documentación (`README`, `docs/`) | 90 % | Verificar contra el código y corregir la redacción |
| Docker, scripts y configuración | 80 % | Probar puertos, volúmenes y arranque completo |

## 3. Herramientas usadas

- Asistente de código **OpenCode**.
- Modelo **DeepSeek V4.1 Flash** para generación y revisión de código y documentación.
- Herramientas de línea de comandos, CMake, Docker, PostgreSQL, pytest y pruebas propias.

## 4. Qué hizo la IA y qué hizo el equipo

La IA apoyó en:

- generación de código repetitivo y de infraestructura;
- propuestas de estructuras y consultas SQL;
- redacción inicial de la documentación;
- ejemplos de pruebas y comandos de verificación.

El equipo hizo:

- elección de las estructuras y del modelo de datos;
- revisión de la normalización y de las relaciones;
- ejecución de compilaciones, pruebas y despliegues;
- corrección de errores de concurrencia, JSON y auto-despacho;
- validación del panel en el navegador;
- decisión final sobre qué se entrega y qué se descarta.

## 5. Declaración de originalidad

El equipo entiende las estructuras y el código entregados, verificó su funcionamiento y
asume la responsabilidad del contenido. La IA se usó como herramienta de apoyo, no como
sustituto del aprendizaje ni de la sustentación.
