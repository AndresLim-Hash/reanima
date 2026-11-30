"""Inventario de la ayuda integrada de Reanima, sacado del propio plugin.

La fuente de los textos es el código (Source/HelpText.cpp, Source/TabGuides.cpp y los recorridos de
Source/PluginEditor.cpp). `ReanimaSnapshot <carpeta> manual` los vuelca a <carpeta>/ayuda.json con lo que el plugin
muestra de verdad; este script lo convierte en docs/manual/ayuda_integrada.md (qué texto tiene cada control y cada paso
de cada recorrido) y comprueba que los manuales sólo citan controles que existen.

Uso:  python extraer_ayuda.py <carpeta de ReanimaSnapshot manual>
"""
import json
import re
import sys
from pathlib import Path

AQUI = Path(__file__).resolve().parent


def md(texto: str) -> str:
    return texto.replace("|", "\\|").replace("\n", "<br>")


def main() -> int:
    carpeta = Path(sys.argv[1]) if len(sys.argv) > 1 else AQUI / "capturas"
    ayuda = json.loads((carpeta / "ayuda.json").read_text(encoding="utf-8"))
    out = ["# Ayuda integrada de Reanima: inventario generado",
           "",
           "Generado por `docs/manual/extraer_ayuda.py` a partir de lo que el plugin muestra (`ReanimaSnapshot <carpeta> manual`).",
           "**No se edita a mano:** los textos se cambian en el código y se vuelve a generar. Qué archivo manda:",
           "",
           "| Texto | Archivo fuente |",
           "|---|---|",
           "| Tooltips de parámetros y efectos | `Source/HelpText.cpp` (`Help::forParam`, `forFxType`, `forFxParam`) |",
           "| Tooltips de botones, dibujos y medidores | junto a cada control (`setTooltip` en `Source/*.cpp`) |",
           "| Guías de pestaña (3 niveles) | `Source/TabGuides.cpp` |",
           "| Bienvenida y Guía rápida | `Source/PluginEditor.cpp` (`startWelcome`, `buildGuide`) |",
           "| Manuales PDF | `docs/manual/guia_rapida.html`, `docs/manual/guia_completa.html` (+ `estilo.css`, `diagramas/`) |",
           ""]

    params = ayuda["parametros"]
    out += ["## 1. Tooltips de los parámetros", "",
            f"{len(params)} parámetros (las ranuras de efecto se documentan aparte).", "",
            "| id | Nombre | Opciones | Tooltip |", "|---|---|---|---|"]
    for p in params:
        out.append(f"| `{p['id']}` | {md(p['nombre'])} | {md(p['opciones'].replace('|', ' · '))} | {md(p['ayuda'])} |")

    out += ["", "## 2. Tooltips de los efectos", ""]
    for fx in ayuda["efectos"]:
        out += [f"### {fx['nombre']}", "", md(fx["ayuda"]), "", "| Mando | Tooltip |", "|---|---|"]
        out += [f"| {md(n)} | {md(t)} |" for n, t in fx["parametros"]]
        out.append("")

    out += ["## 3. Otros tooltips de la ventana", "", "| Control | Tooltip |", "|---|---|"]
    vistos = set()
    for nombre, tip in ayuda["otros"]:
        clave = (nombre, tip)
        if clave in vistos:
            continue
        vistos.add(clave)
        out.append(f"| {md(nombre or '(sin nombre)')} | {md(tip)} |")

    niveles = {0: "", 1: "Fundamentos", 2: "Práctica", 3: "Avanzado"}
    out += ["", "## 4. Recorridos", ""]
    for clave in [k for k in ayuda if k in ("bienvenida", "guia_rapida") or k.startswith("guia_")]:
        if clave in ("parametros", "efectos", "otros"):
            continue
        pasos = ayuda[clave]
        out += [f"### {clave.replace('_', ' ')} ({len(pasos)} pasos)", "", "| # | Nivel | Título | Texto | Pruébalo | Resultado | Para empezar |",
                "|---|---|---|---|---|---|---|"]
        for i, s in enumerate(pasos, 1):
            out.append(f"| {i} | {niveles.get(s['nivel'], '')} | {md(s['titulo'])} | {md(s['texto'])} | {md(s['pruebalo'])} | "
                       f"{md(s['resultado'])} | {md(s['para_empezar'])} |")
        out.append("")

    (AQUI / "ayuda_integrada.md").write_text("\n".join(out) + "\n", encoding="utf-8")

    # Los manuales citan controles con <span class="ctl">Nombre</span>: cada uno debe existir en el plugin (nombre de un
    # parámetro, una opción de un menú, un mando de un efecto o el texto de un botón).
    conocidos = set()
    for p in params:
        conocidos.add(p["nombre"])
        conocidos.update(o for o in p["opciones"].split("|") if o)
    for fx in ayuda["efectos"]:
        conocidos.add(fx["nombre"])
        conocidos.update(n for n, _ in fx["parametros"])
    conocidos.update(n for n, _ in ayuda["otros"] if n)
    extra = AQUI / "nombres_en_pantalla.txt"     # etiquetas que no son parámetros (títulos cortos de los mandos, etc.)
    if extra.exists():
        conocidos.update(l.strip() for l in extra.read_text(encoding="utf-8").splitlines() if l.strip() and not l.startswith("#"))
    fallos = 0
    for html in ("guia_rapida.html", "guia_completa.html"):
        ruta = AQUI / html
        if not ruta.exists():
            continue
        for nombre in sorted(set(re.findall(r'<span class="ctl">([^<]+)</span>', ruta.read_text(encoding="utf-8")))):
            if nombre not in conocidos:
                print(f"{html}: «{nombre}» no es un control del plugin")
                fallos += 1
    print(f"ayuda_integrada.md: {len(params)} parámetros; {fallos} nombres desconocidos en los manuales")
    return 1 if fallos else 0


if __name__ == "__main__":
    sys.exit(main())
