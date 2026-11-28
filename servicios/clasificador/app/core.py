from __future__ import annotations

from typing import Any

import httpx


class ErrorCore(RuntimeError):
    def __init__(self, codigo: int, detalle: str) -> None:
        super().__init__(detalle)
        self.codigo = codigo
        self.detalle = detalle


class ClienteCore:
    """Cliente HTTP hacia el servidor C++ que posee colas y recursos reales."""

    def __init__(self, base_url: str) -> None:
        self.base_url = base_url.rstrip("/")

    async def _solicitar(
        self,
        metodo: str,
        ruta: str,
        *,
        json: Any | None = None,
        params: dict[str, Any] | None = None,
        timeout: float = 20.0,
    ) -> Any:
        url = f"{self.base_url}{ruta}"
        try:
            async with httpx.AsyncClient(timeout=timeout) as cliente:
                respuesta = await cliente.request(
                    metodo,
                    url,
                    json=json,
                    params=params,
                )
        except httpx.HTTPError as exc:
            raise ErrorCore(
                503,
                f"No se pudo conectar con el motor C++ en {url}: {exc}",
            ) from exc

        if respuesta.status_code >= 400:
            detalle = respuesta.text[:400].strip()
            try:
                datos = respuesta.json()
                if isinstance(datos, dict) and isinstance(datos.get("detail"), str):
                    detalle = datos["detail"]
            except ValueError:
                pass
            raise ErrorCore(
                respuesta.status_code,
                detalle or f"El motor C++ respondió {respuesta.status_code}.",
            )

        if not respuesta.content:
            return {}
        try:
            return respuesta.json()
        except ValueError as exc:
            raise ErrorCore(502, "El motor C++ devolvió una respuesta no JSON.") from exc

    async def salud(self) -> bool:
        try:
            await self._solicitar("GET", "/api/salud", timeout=3.0)
            return True
        except ErrorCore:
            return False

    async def salud_detalle(self) -> dict:
        """Detalle del motor C++ (mapa, auditoría y simulación) para /salud."""
        try:
            datos = await self._solicitar("GET", "/api/salud", timeout=3.0)
            return datos if isinstance(datos, dict) else {}
        except ErrorCore:
            return {}

    async def listar_colas(self) -> list[dict]:
        datos = await self._solicitar("GET", "/api/colas")
        return datos.get("emergencias", []) if isinstance(datos, dict) else []

    async def listar_emergencias(
        self,
        estado: str | None = None,
        departamento: str | None = None,
    ) -> list[dict]:
        params = {}
        if estado:
            params["estado"] = estado
        if departamento:
            params["departamento"] = departamento
        datos = await self._solicitar("GET", "/api/emergencias", params=params)
        return datos.get("emergencias", []) if isinstance(datos, dict) else []

    async def obtener_emergencia(self, identificador: str) -> dict:
        return await self._solicitar("GET", f"/api/emergencias/{identificador}")

    async def crear_emergencia(self, datos: dict) -> dict:
        return await self._solicitar("POST", "/api/emergencias", json=datos)

    async def atender_emergencia(
        self,
        identificador: str,
        departamento: str,
        atendida: bool = True,
    ) -> dict:
        return await self._solicitar(
            "POST",
            f"/api/emergencias/{identificador}/atender",
            json={"departamento": departamento, "atendida": atendida},
        )

    async def listar_unidades(self) -> list[dict]:
        datos = await self._solicitar("GET", "/api/unidades")
        return datos.get("unidades", []) if isinstance(datos, dict) else []

    async def registrar_unidad(self, datos: dict) -> dict:
        return await self._solicitar("POST", "/api/unidades", json=datos)

    async def liberar_unidad(self, identificador: str) -> dict:
        return await self._solicitar(
            "POST", f"/api/unidades/{identificador}/liberar"
        )

    async def reiniciar(self) -> dict:
        return await self._solicitar("POST", "/api/operaciones/reiniciar")

    # ------------------------------------------------------------------
    # Mapa, simulación y flota
    # ------------------------------------------------------------------
    async def obtener_mapa(self) -> dict:
        return await self._solicitar("GET", "/api/mapa", timeout=45.0)

    async def simulacion_paso(self, cantidad: int = 1, zona: str = "") -> dict:
        return await self._solicitar(
            "POST", "/api/simulacion/paso", json={"cantidad": cantidad, "zona": zona}
        )

    async def simulacion_iniciar(self, intervalo_seg: int = 15) -> dict:
        return await self._solicitar(
            "POST", "/api/simulacion/iniciar", json={"intervalo_seg": intervalo_seg}
        )

    async def simulacion_detener(self) -> dict:
        return await self._solicitar("POST", "/api/simulacion/detener")

    async def simulacion_estado(self) -> dict:
        return await self._solicitar("GET", "/api/simulacion/estado")

    async def automatizacion_estado(self) -> dict:
        return await self._solicitar("GET", "/api/automatizacion/estado")

    async def automatizacion_iniciar(self, minutos_por_segundo: float = 1.0) -> dict:
        return await self._solicitar(
            "POST",
            "/api/automatizacion/iniciar",
            json={"minutos_por_segundo": minutos_por_segundo},
        )

    async def automatizacion_detener(self) -> dict:
        return await self._solicitar("POST", "/api/automatizacion/detener")

    async def automatizacion_paso(self, minutos: float = 1.0) -> dict:
        return await self._solicitar(
            "POST", "/api/automatizacion/paso", json={"minutos": minutos}
        )

    async def regenerar_flota(
        self, por_departamento: int = 3, persistir: bool = True
    ) -> dict:
        return await self._solicitar(
            "POST",
            "/api/flota/regenerar",
            json={"por_departamento": por_departamento, "persistir": persistir},
        )

    async def inicializar_operacion(
        self, unidades_por_departamento: int = 3, emergencias_iniciales: int = 10
    ) -> dict:
        return await self._solicitar(
            "POST",
            "/api/operaciones/inicializar",
            json={
                "unidades_por_departamento": unidades_por_departamento,
                "emergencias_iniciales": emergencias_iniciales,
            },
        )

    # ------------------------------------------------------------------
    # Auditoría PostgreSQL
    # ------------------------------------------------------------------
    async def auditoria(
        self,
        tipo: str | None = None,
        entidad: str | None = None,
        entidad_id: str | None = None,
        q: str | None = None,
        limite: int = 50,
        desplazamiento: int = 0,
    ) -> dict:
        params: dict[str, Any] = {"limite": limite, "desplazamiento": desplazamiento}
        if tipo:
            params["tipo"] = tipo
        if entidad:
            params["entidad"] = entidad
        if entidad_id:
            params["entidad_id"] = entidad_id
        if q:
            params["q"] = q
        return await self._solicitar("GET", "/api/auditoria", params=params)

    async def auditoria_resumen(self) -> dict:
        return await self._solicitar("GET", "/api/auditoria/resumen")

    async def auditoria_csv(
        self,
        tipo: str | None = None,
        entidad: str | None = None,
        entidad_id: str | None = None,
        q: str | None = None,
    ) -> str:
        params = {k: v for k, v in {
            "tipo": tipo, "entidad": entidad, "entidad_id": entidad_id, "q": q
        }.items() if v}
        url = f"{self.base_url}/api/auditoria/export.csv"
        try:
            async with httpx.AsyncClient(timeout=45.0) as cliente:
                respuesta = await cliente.get(url, params=params)
        except httpx.HTTPError as exc:
            raise ErrorCore(503, f"No se pudo conectar con el motor C++: {exc}") from exc
        if respuesta.status_code >= 400:
            raise ErrorCore(respuesta.status_code, respuesta.text[:400].strip())
        return respuesta.text

    # ------------------------------------------------------------------
    # Encuestas (árbol binario de búsqueda en el motor C++)
    # ------------------------------------------------------------------
    async def encuestas(self) -> dict:
        return await self._solicitar("GET", "/api/encuestas")

    async def encuestas_rango(self, minimo: int, maximo: int) -> dict:
        return await self._solicitar(
            "GET", "/api/encuestas/rango", params={"min": minimo, "max": maximo}
        )

    async def crear_encuesta(self, datos: dict) -> dict:
        return await self._solicitar("POST", "/api/encuestas", json=datos)

    async def regenerar_encuestas(self, cantidad: int = 25) -> dict:
        return await self._solicitar(
            "POST", "/api/encuestas/regenerar", json={"cantidad": cantidad}
        )

    async def eliminar_encuesta(self, identificador: str, calificacion: int | None = None) -> dict:
        params = {"calificacion": calificacion} if calificacion is not None else None
        return await self._solicitar(
            "DELETE", f"/api/encuestas/{identificador}", params=params
        )
