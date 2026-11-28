#!/usr/bin/env python3
"""Genera los datos geográficos reales de Bogotá que usa el panel.

Fuentes (datos abiertos, licencia abierta):
  * Localidades: TopoJSON de Maurix Suárez (IDECA), compartido por jupaneira.
  * Red vial arterial: "Eje vial. POT Bogotá D.C." del portal de Datos Abiertos
    de Bogotá (Decreto 555 de 2021).

El script es reproducible y no necesita el portal si los archivos fuente ya
están en scripts/data/. Escribe:
  * Panel-de-Emergencias-Pixel/data/bogota-localidades.geojson
  * config/mapa.json  (nodos, aristas, zonas, instalaciones y bbox)
  * config/unidades.json y config/unidades.example.json (semilla de flota)

Uso:
    python scripts/generar_mapa_bogota.py
"""

from __future__ import annotations

import json
import math
import random
import urllib.request
from pathlib import Path

RAIZ = Path(__file__).resolve().parent.parent
DATA = RAIZ / "scripts" / "data"
PANEL_DATA = RAIZ / "Panel-de-Emergencias-Pixel" / "data"
CONFIG = RAIZ / "config"

TOPOJSON_URL = (
    "https://gist.githubusercontent.com/jupaneira/"
    "a02af9ac03957aed15939ef72bfecfd2/raw/"
    "c1a183aec6c39e4458f7a36c39b34e6919647625/bta_localidades.json"
)
EJE_VIAL_URL = (
    "https://datosabiertos.bogota.gov.co/dataset/"
    "95cf10a5-3205-42d3-83c5-8a48abe59a9e/resource/"
    "d1e6d1a5-c310-462d-981e-a7e983dd6760/download/eje_vial.geojson"
)

# Área urbana de Bogotá (sin Sumapaz, que es rural y enorme).
BBOX = {"norte": 4.837, "sur": 4.470, "oeste": -74.230, "este": -74.000}

# Localidades urbanas y los departamentos que operan en cada una.
# La asignación es operativa (no administrativa): cada organismo tiene bases en
# esas zonas y desde allí atiende. Un mismo departamento puede cubrir varias.
ZONAS = {
    "Usaquen": ["ambulancia", "policia"],
    "Chapinero": ["policia", "ambulancia"],
    "Santa Fe": ["policia", "bomberos"],
    "San Cristobal": ["defensa_civil", "bomberos"],
    "Usme": ["defensa_civil"],
    "Tunjuelito": ["defensa_civil", "bomberos"],
    "Bosa": ["defensa_civil", "ambulancia"],
    "Kennedy": ["bomberos", "ambulancia"],
    "Fontibon": ["bomberos"],
    "Engativa": ["bomberos", "ambulancia"],
    "Suba": ["bomberos", "ambulancia"],
    "Barrios Unidos": ["policia", "ambulancia"],
    "Teusaquillo": ["policia", "ambulancia"],
    "Los Martires": ["policia", "bomberos"],
    "Antonio Narino": ["defensa_civil"],
    "Puente Aranda": ["bomberos", "policia"],
    "La Candelaria": ["policia"],
    "Rafael Uribe Uribe": ["defensa_civil", "ambulancia"],
    "Ciudad Bolivar": ["defensa_civil", "bomberos"],
}

PESOS = {
    "Usaquen": 500000,
    "Chapinero": 130000,
    "Santa Fe": 110000,
    "San Cristobal": 400000,
    "Usme": 350000,
    "Tunjuelito": 200000,
    "Bosa": 700000,
    "Kennedy": 1100000,
    "Fontibon": 400000,
    "Engativa": 900000,
    "Suba": 1200000,
    "Barrios Unidos": 250000,
    "Teusaquillo": 150000,
    "Los Martires": 100000,
    "Antonio Narino": 110000,
    "Puente Aranda": 250000,
    "La Candelaria": 25000,
    "Rafael Uribe Uribe": 380000,
    "Ciudad Bolivar": 800000,
}

# Bases y hospitales reales (coordenadas aproximadas, suficientes para el mapa).
INSTALACIONES = [
    ("BOM-01", "Estación Centro de Bomberos", "bomberos", 4.5981, -74.0760),
    ("BOM-02", "Estación Suba", "bomberos", 4.7410, -74.0840),
    ("BOM-03", "Estación Kennedy", "bomberos", 4.6280, -74.1560),
    ("BOM-04", "Estación Engativá", "bomberos", 4.6940, -74.1250),
    ("POL-01", "CAI Chapinero", "policia", 4.6480, -74.0620),
    ("POL-02", "CAI Teusaquillo", "policia", 4.6280, -74.0700),
    ("POL-03", "CAI Santa Fe", "policia", 4.5980, -74.0700),
    ("POL-04", "CAI Los Mártires", "policia", 4.6050, -74.0850),
    ("AMB-01", "Hospital San Ignacio", "ambulancia", 4.5960, -74.0680),
    ("AMB-02", "Hospital de Kennedy", "ambulancia", 4.6240, -74.1520),
    ("AMB-03", "Hospital Simón Bolívar", "ambulancia", 4.7420, -74.0450),
    ("AMB-04", "Clínica Shaio", "ambulancia", 4.7520, -74.0550),
    ("DC-01", "Defensa Civil — Sur", "defensa_civil", 4.5600, -74.1100),
    ("DC-02", "Defensa Civil — Usme", "defensa_civil", 4.5100, -74.1200),
    ("DC-03", "Defensa Civil — San Cristóbal", "defensa_civil", 4.5600, -74.0700),
]

# Velocidad de referencia por clasificación vial (km/h).
VELOCIDAD = {"A-0": 60, "A-1": 50, "A-2": 40, "A-3": 30, "A-3E": 30,
             "RP": 45, "RS": 40, "RT": 35}


def descargar(url: str, destino: Path) -> None:
    if destino.exists():
        return
    destino.parent.mkdir(parents=True, exist_ok=True)
    print(f"Descargando {url}")
    with urllib.request.urlopen(url, timeout=120) as respuesta:
        destino.write_bytes(respuesta.read())


def normalizar(texto: str) -> str:
    import unicodedata

    sin = unicodedata.normalize("NFD", texto)
    sin = "".join(c for c in sin if unicodedata.category(c) != "Mn")
    return sin.lower().replace("-", " ").replace("_", " ").strip()


def distancia_km(lat1: float, lng1: float, lat2: float, lng2: float) -> float:
    radio = 6371.0088
    p1, p2 = math.radians(lat1), math.radians(lat2)
    dp = math.radians(lat2 - lat1)
    dl = math.radians(lng2 - lng1)
    a = math.sin(dp / 2) ** 2 + math.cos(p1) * math.cos(p2) * math.sin(dl / 2) ** 2
    return 2 * radio * math.asin(math.sqrt(a))


def perpendicular(p, a, b) -> float:
    if a == b:
        return math.hypot(p[0] - a[0], p[1] - a[1])
    t = ((p[0] - a[0]) * (b[0] - a[0]) + (p[1] - a[1]) * (b[1] - a[1])) / (
        (b[0] - a[0]) ** 2 + (b[1] - a[1]) ** 2
    )
    t = max(0.0, min(1.0, t))
    px, py = a[0] + t * (b[0] - a[0]), a[1] + t * (b[1] - a[1])
    return math.hypot(p[0] - px, p[1] - py)


def simplificar(puntos: list[list[float]], tolerancia: float) -> list[list[float]]:
    if len(puntos) <= 2:
        return puntos
    a, b = puntos[0], puntos[-1]
    indice, maxima = 0, -1.0
    for i in range(1, len(puntos) - 1):
        d = perpendicular(puntos[i], a, b)
        if d > maxima:
            indice, maxima = i, d
    if maxima > tolerancia:
        izquierda = simplificar(puntos[: indice + 1], tolerancia)
        derecha = simplificar(puntos[indice:], tolerancia)
        return izquierda[:-1] + derecha
    return [a, b]


def decodificar_topojson(topo: dict) -> list[dict]:
    escala = topo["transform"]["scale"]
    traslado = topo["transform"]["translate"]
    arcos: list[list[list[float]]] = []
    for arco in topo["arcs"]:
        x = y = 0
        puntos = []
        for dx, dy in arco:
            x += dx
            y += dy
            puntos.append([x * escala[0] + traslado[0], y * escala[1] + traslado[1]])
        arcos.append(puntos)

    def anillo(ids: list[int]) -> list[list[float]]:
        resultado: list[list[float]] = []
        for indice in ids:
            puntos = arcos[indice] if indice >= 0 else list(reversed(arcos[~indice]))
            if resultado:
                puntos = puntos[1:]
            resultado.extend(puntos)
        return resultado

    coleccion = next(iter(topo["objects"].values()))
    features = []
    for geometria in coleccion["geometries"]:
        tipo = geometria["type"]
        if tipo == "Polygon":
            anillos = [anillo(a) for a in geometria["arcs"]]
            geo = {"type": "Polygon", "coordinates": anillos}
        elif tipo == "MultiPolygon":
            geo = {
                "type": "MultiPolygon",
                "coordinates": [
                    [anillo(a) for a in poligono] for poligono in geometria["arcs"]
                ],
            }
        else:
            continue
        props = geometria.get("properties", {})
        features.append(
            {
                "type": "Feature",
                "properties": {
                    "nombre": props.get("NOMBRE", "Sin nombre").title(),
                    "codigo": props.get("CODIGO_LOC", ""),
                },
                "geometry": geo,
            }
        )
    return features


def centroide(anillo: list[list[float]]) -> tuple[float, float]:
    # Centroide aproximado del polígono (media de vértices ponderada por área).
    area = 0.0
    cx = cy = 0.0
    for i in range(len(anillo) - 1):
        x1, y1 = anillo[i]
        x2, y2 = anillo[i + 1]
        factor = x1 * y2 - x2 * y1
        area += factor
        cx += (x1 + x2) * factor
        cy += (y1 + y2) * factor
    area *= 0.5
    if abs(area) < 1e-12:
        return anillo[0][1], anillo[0][0]
    return cy / (6 * area), cx / (6 * area)


def punto_en_poligono(lat: float, lng: float, poligono: list[list[float]]) -> bool:
    """`poligono` usa el orden [lat, lng] (como se publica en mapa.json)."""
    dentro = False
    j = len(poligono) - 1
    for i, (plat, plng) in enumerate(poligono):
        jlat, jlng = poligono[j][0], poligono[j][1]
        if (plat > lat) != (jlat > lat):
            corte = (jlng - plng) * (lat - plat) / (jlat - plat) + plng
            if lng < corte:
                dentro = not dentro
        j = i
    return dentro


def conectar_componentes(nodos: list[dict], aristas: list[dict]) -> list[dict]:
    """Une las componentes del grafo con enlaces cortos entre nodos cercanos."""
    total = len(nodos)
    if total == 0:
        return aristas

    padre = list(range(total))

    def raiz(x: int) -> int:
        while padre[x] != x:
            padre[x] = padre[padre[x]]
            x = padre[x]
        return x

    def unir(a: int, b: int) -> bool:
        ra, rb = raiz(a), raiz(b)
        if ra == rb:
            return False
        padre[rb] = ra
        return True

    for e in aristas:
        unir(e["a"], e["b"])

    # Rejilla espacial de ~250 m para buscar el nodo más cercano de otra
    # componente sin comparar todos contra todos.
    from collections import defaultdict

    def celda(lat: float, lng: float) -> tuple[int, int]:
        return int(lat / 0.0025), int(lng / 0.0025)

    def vecinas(lat: float, lng: float):
        ci, cj = celda(lat, lng)
        for di in (-1, 0, 1):
            for dj in (-1, 0, 1):
                yield ci + di, cj + dj

    def buscar_par(maximo_km: float = 1.2):
        rejilla: dict[tuple[int, int], list[int]] = defaultdict(list)
        for i, nodo in enumerate(nodos):
            rejilla[celda(nodo["lat"], nodo["lng"])].append(i)
        mejor = None
        for i, nodo in enumerate(nodos):
            for c in vecinas(nodo["lat"], nodo["lng"]):
                for j in rejilla.get(c, ()):  # type: ignore[arg-type]
                    if raiz(i) == raiz(j):
                        continue
                    otro = nodos[j]
                    d = distancia_km(nodo["lat"], nodo["lng"], otro["lat"], otro["lng"])
                    if d <= maximo_km and (mejor is None or d < mejor[0]):
                        mejor = (d, i, j)
        return mejor

    while True:
        componentes = {raiz(i) for i in range(total)}
        if len(componentes) <= 1:
            break
        par = buscar_par()
        if par is None:
            break
        d, i, j = par
        unir(i, j)
        a, b = nodos[i], nodos[j]
        aristas.append(
            {
                "a": i,
                "b": j,
                "km": round(d, 4),
                "doble_sentido": True,
                "vel_max_kmh": 25,
                "enlace": True,
            }
        )

    print(f"Enlaces entre componentes: {len(aristas)} aristas totales.")
    return aristas


def construir_mapas(localidades: list[dict]) -> None:
    # 1) GeoJSON para el panel (solo las localidades urbanas, simplificadas).
    features_panel = []
    for feature in localidades:
        nombre = feature["properties"]["nombre"]
        if normalizar(nombre) not in {normalizar(z) for z in ZONAS}:
            continue
        geo = feature["geometry"]
        if geo["type"] == "Polygon":
            geo["coordinates"] = [
                simplificar(anillo, 0.00025) for anillo in geo["coordinates"]
            ]
        else:
            geo["coordinates"] = [
                [simplificar(anillo, 0.00025) for anillo in poligono]
                for poligono in geo["coordinates"]
            ]
        features_panel.append(feature)

    PANEL_DATA.mkdir(parents=True, exist_ok=True)
    with open(PANEL_DATA / "bogota-localidades.geojson", "w", encoding="utf-8") as f:
        json.dump(
            {"type": "FeatureCollection", "features": features_panel},
            f,
            ensure_ascii=False,
            separators=(",", ":"),
        )

    # 2) Zonas: polígono principal + centro + departamentos + peso.
    zonas = []
    for feature in localidades:
        nombre = feature["properties"]["nombre"]
        clave = normalizar(nombre)
        original = next((z for z in ZONAS if normalizar(z) == clave), None)
        if original is None:
            continue
        geo = feature["geometry"]
        if geo["type"] == "Polygon":
            anillo = geo["coordinates"][0]
        else:
            anillo = max(geo["coordinates"], key=lambda p: len(p[0]))[0]
        anillo = simplificar(anillo, 0.00035)
        lat, lng = centroide(anillo)
        zonas.append(
            {
                "id": clave.replace(" ", "_"),
                "nombre": original,
                "departamentos": ZONAS[original],
                "peso": PESOS.get(original, 100000),
                "centro": {"lat": round(lat, 6), "lng": round(lng, 6)},
                "poligono": [[round(p[1], 6), round(p[0], 6)] for p in anillo],
            }
        )

    # 3) Grafo vial: nodos en cada vértice simplificado y aristas consecutivas.
    with open(DATA / "eje_vial.geojson", encoding="utf-8") as f:
        eje = json.load(f)

    nodos: dict[tuple[float, float], int] = {}
    lista_nodos: list[dict] = []
    aristas: list[dict] = []

    def nodo_id(lat: float, lng: float) -> int:
        # 4 decimales ≈ 11 m: une carriles y extremos de vías cercanas.
        clave = (round(lat, 4), round(lng, 4))
        if clave not in nodos:
            nodos[clave] = len(lista_nodos)
            lista_nodos.append(
                {"nombre": f"N{len(lista_nodos)}", "lat": clave[0], "lng": clave[1]}
            )
        return nodos[clave]

    # El GeoJSON descargado viene en el sistema local de Bogotá
    # (ESRI:102232, plano cartesiano IGAC). Se convierte a WGS84.
    from pyproj import Transformer

    transformer = Transformer.from_crs("ESRI:102232", "EPSG:4326", always_xy=True)

    vistos: set[tuple[int, int]] = set()
    total_lineas = 0
    for feature in eje["features"]:
        props = feature["properties"]
        tipo = props.get("TIPO_VIA", "A-3")
        if tipo not in ("A-0", "A-1", "A-2", "A-3"):
            continue
        coordenadas = feature["geometry"]["coordinates"]
        if not coordenadas:
            continue
        puntos = []
        for x, y in coordenadas:
            lng, lat = transformer.transform(x, y)
            puntos.append([lng, lat])
        puntos = simplificar(puntos, 0.00022)
        # Solo el área urbana.
        puntos = [
            p
            for p in puntos
            if BBOX["sur"] - 0.02 <= p[1] <= BBOX["norte"] + 0.02
            and BBOX["oeste"] - 0.02 <= p[0] <= BBOX["este"] + 0.02
        ]
        if len(puntos) < 2:
            continue
        total_lineas += 1
        anterior = nodo_id(puntos[0][1], puntos[0][0])
        for p in puntos[1:]:
            actual = nodo_id(p[1], p[0])
            if actual != anterior:
                llave = (min(anterior, actual), max(anterior, actual))
                if llave not in vistos:
                    vistos.add(llave)
                    a = lista_nodos[anterior]
                    b = lista_nodos[actual]
                    km = distancia_km(a["lat"], a["lng"], b["lat"], b["lng"])
                    if km > 0.0005:
                        aristas.append(
                            {
                                "a": anterior,
                                "b": actual,
                                "km": round(km, 4),
                                "doble_sentido": True,
                                "vel_max_kmh": VELOCIDAD.get(tipo, 40),
                            }
                        )
            anterior = actual

    # 4) Conectar componentes aisladas. Los ejes viales vienen como líneas
    # independientes; se añaden enlaces cortos entre los extremos más cercanos
    # para que Dijkstra pueda atravesar toda la ciudad.
    aristas = conectar_componentes(lista_nodos, aristas)

    # 5) Zona de cada nodo (para la simulación y el panel).
    for nodo in lista_nodos:
        nodo["zona"] = None
        for zona in zonas:
            if punto_en_poligono(nodo["lat"], nodo["lng"], zona["poligono"]):
                nodo["zona"] = zona["id"]
                break

    instalaciones = [
        {
            "id": iid,
            "nombre": nombre,
            "tipo": tipo,
            "lat": lat,
            "lng": lng,
            "ficticia": False,
            "verificada": False,
        }
        for iid, nombre, tipo, lat, lng in INSTALACIONES
    ]

    mapa = {
        "nombre": "Bogotá D.C. — red vial arterial (Datos Abiertos Bogotá)",
        "simulacion": False,
        "fuente": {
            "red_vial": "Eje vial POT Bogotá D.C., Datos Abiertos Bogotá (Decreto 555 de 2021)",
            "localidades": "Localidades de Bogotá D.C. (IDECA / Maurix Suárez)",
            "licencia": "Datos abiertos — atribución requerida",
        },
        "bbox": BBOX,
        "nodos": lista_nodos,
        "aristas": aristas,
        "zonas": zonas,
        "instalaciones": instalaciones,
    }
    CONFIG.mkdir(parents=True, exist_ok=True)
    with open(CONFIG / "mapa.json", "w", encoding="utf-8") as f:
        json.dump(mapa, f, ensure_ascii=False, separators=(",", ":"))

    print(
        f"Mapa: {len(lista_nodos)} nodos, {len(aristas)} aristas, "
        f"{len(zonas)} zonas, {total_lineas} ejes viales."
    )
    generar_flota(zonas, lista_nodos)


def generar_flota(zonas: list[dict], nodos: list[dict]) -> None:
    rng = random.Random(20261128)
    por_departamento = {
        "bomberos": ("BOM", 4),
        "policia": ("POL", 4),
        "ambulancia": ("AMB", 4),
        "defensa_civil": ("DC", 3),
    }
    unidades = []
    for departamento, (prefijo, cantidad) in por_departamento.items():
        candidatas = [z for z in zonas if departamento in z["departamentos"]]
        for i in range(cantidad):
            zona = candidatas[i % len(candidatas)]
            # Se ubica la unidad junto a una vía de su zona (a <= 60 m), para que
            # el enganche al grafo vial siempre encuentre un nodo cercano.
            candidatos = [n for n in nodos if n.get("zona") == zona["id"]]
            if not candidatos:
                candidatos = nodos
            base = rng.choice(candidatos)
            lat = base["lat"] + rng.uniform(-0.0005, 0.0005)
            lng = base["lng"] + rng.uniform(-0.0005, 0.0005)
            x = round((lng - BBOX["oeste"]) / (BBOX["este"] - BBOX["oeste"]) * 1000)
            y = round((BBOX["norte"] - lat) / (BBOX["norte"] - BBOX["sur"]) * 1000)
            unidades.append(
                {
                    "id": f"{prefijo}-{i + 1:02d}",
                    "departamento": departamento,
                    "x": max(0, min(1000, x)),
                    "y": max(0, min(1000, y)),
                    "lat": round(lat, 6),
                    "lng": round(lng, 6),
                    "zona": zona["id"],
                    "efectividad": round(rng.uniform(0.62, 0.96), 2),
                    "velocidad": rng.choice([38, 42, 46, 50, 54]),
                }
            )
    documento = {"unidades": unidades}
    with open(CONFIG / "unidades.json", "w", encoding="utf-8") as f:
        json.dump(documento, f, ensure_ascii=False, indent=2)
    with open(CONFIG / "unidades.example.json", "w", encoding="utf-8") as f:
        json.dump(documento, f, ensure_ascii=False, indent=2)
    print(f"Flota semilla: {len(unidades)} unidades.")


def main() -> None:
    DATA.mkdir(parents=True, exist_ok=True)
    descargar(TOPOJSON_URL, DATA / "bta_localidades.json")
    descargar(EJE_VIAL_URL, DATA / "eje_vial.geojson")

    with open(DATA / "bta_localidades.json", encoding="utf-8") as f:
        topo = json.load(f)
    localidades = decodificar_topojson(topo)
    construir_mapas(localidades)


if __name__ == "__main__":
    main()
