import concurrent.futures
import sys
import urllib.request

base = sys.argv[1] if len(sys.argv) > 1 else 'http://127.0.0.1:9103/api'
paths = ['mapa', 'colas', 'unidades', 'simulacion/estado', 'salud']


def pedir(_):
    for path in paths:
        try:
            with urllib.request.urlopen(f'{base}/{path}', timeout=20) as r:
                r.read()
        except Exception as exc:
            return f'{path}: {exc}'
    return None


with concurrent.futures.ThreadPoolExecutor(max_workers=16) as pool:
    resultados = list(pool.map(pedir, range(80)))
errores = [r for r in resultados if r]
print('peticiones ok:', len(resultados) - len(errores), 'errores:', len(errores))
for error in errores[:5]:
    print(error)
