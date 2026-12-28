"""Construye los dos manuales de Reanima en PDF a partir de sus fuentes HTML.

    python construir.py              # los dos PDF
    python construir.py rapida       # sólo la Guía rápida
    python construir.py --revisar    # además, una imagen de cada página en _construido/paginas (control de calidad)

Fuentes (todo editable, en docs/manual):
    guia_rapida.html, guia_completa.html   el texto
    estilo.css                             la identidad visual (colores de Source/Look.h, Segoe UI)
    diagramas/*.svg                        los diagramas, insertados con <!--#svg diagramas/x.svg-->
    capturas/                              capturas reales: ReanimaSnapshot docs/manual/capturas manual "<sample>"
Requisitos: Google Chrome (impresión a PDF sin cabeceras) y Python con PyMuPDF y Pillow.

Qué hace, por orden:
 1. recorta de las capturas los paneles que piden los manuales (RECORTES, con capturas/secciones.json);
 2. coloca las marcas numeradas (<span class="marca" data-en="captura:clave">) sobre su control;
 3. inserta los diagramas y genera el índice a partir de los títulos;
 4. imprime con Chrome dos veces: la primera para saber en qué página cae cada título y la segunda con esos números;
 5. pone la cabecera de cada página (documento y capítulo), los marcadores del PDF y sus metadatos;
 6. comprueba enlaces, texto buscable, fuentes incrustadas y contraste de los colores de texto.
"""
import html
import json
import re
import subprocess
import sys
from pathlib import Path

import pymupdf
from PIL import Image

AQUI = Path(__file__).resolve().parent
CAPTURAS = AQUI / "capturas"
SALIDA = AQUI / "_construido"
CHROME = Path(r"C:\Program Files\Google\Chrome\Application\chrome.exe")
FUENTE = Path(r"C:\Windows\Fonts\segoeui.ttf")
DISENO = (1280, 800)        # ReanimaEditor::nuevaW, nuevaH (la interfaz Nueva); las capturas son el doble

DOCUMENTOS = {
    "rapida": ("guia_rapida.html", "Reanima — Guía rápida.pdf", "Reanima · Guía rápida",
               "De un solo sample a un instrumento en diez minutos."),
    "completa": ("guia_completa.html", "Reanima — Guía completa.pdf", "Reanima · Guía completa",
                 "Todo Reanima 1.0 beta en tres niveles: Básico, Intermedio y Avanzado."),
}

# Recortes: nombre -> (captura, rectángulo en unidades de la ventana, o claves de secciones.json a unir)
RECORTES = {
    "cabecera": ("sample_motor_a", (0, 0, 1280, 56)),
    "cabecera_pestanas": ("sample_motor_a", (0, 0, 1280, 100)),
    "filtro_lfo1": ("filtro_mod", ["s:FILTRO", "s:ENV 2", "s:LFO 1"]),
    "motor_a": ("sample_motor_a", ["s:MOTOR"]),
    "motor_b": ("sample_motor_b", ["s:MOTOR"]),
    "motor_c": ("sample_motor_c", ["s:MOTOR"]),
    "motor_d": ("sample_motor_d", ["s:MOTOR"]),
    "motor_e": ("sample_motor_e", ["s:MOTOR"]),
    "motor_f": ("sample_motor_f", ["s:MOTOR", "s:DRONE MAKER"]),
    "drone_maker": ("sample_motor_f", ["s:DRONE MAKER"]),
    "timbre": ("sample_mecanismo", ["s:TIMBRE"]),
    "envolvente": ("sample_motor_a", ["s:ENVOLVENTE"]),
    "voz": ("sample_motor_a", ["s:VOZ · AFINACIÓN"]),
    "salida": ("sample_motor_a", ["s:SALIDA"]),
    "forma_onda": ("sample_motor_a", (8, 104, 1164, 346)),
    "filtro": ("filtro_mod", ["s:FILTRO"]),
    "lfos": ("filtro_mod", ["s:LFO 1"]),
    "macros_expresion": ("filtro_mod", ["s:MACROS", "s:EXPRESIÓN MIDI"]),
    "matriz": ("matriz", ["s:MATRIZ"]),
    "sidechain": ("sidechain", ["s:SIDECHAIN"]),
    "master": ("master", ["s:MASTER"]),
    "cadenas": ("fx", ["s:MAIN", "s:BUS 1", "s:BUS 2"]),
    "step_fx_panel": ("step_fx", ["s:STEP FX"]),
    "loop_normal_motor": ("loop_normal", ["s:MOTOR"]),
    "loop_slice_motor": ("loop_slice", ["s:MOTOR"]),
    "tonalidad": ("arp_seq", ["s:TONALIDAD"]),
    "arpegiador": ("arp_seq", ["s:ARPEGIADOR · SECUENCIADOR"]),
    "edicion_paneles": ("edicion", ["s:RECORTE Y NIVEL", "s:BUCLE", "s:ENVOLVENTE DE PITCH"]),
    "calibrado": ("calibrar_teclado", (0, 100, 1280, 600)),
    "guia_burbuja": ("guia_pestana", (0, 0, 1280, 800)),
}


# ---------- apéndice de referencia: los tooltips del plugin, agrupados por panel ----------
GRUPOS = [
    ("MOTOR", "azul", "engine newEngines warpMode sustainType sustainMode reverse stretch flatten breath bedLife variation startPos transientMs transientGain toneGain airGain hitPitch grainMix "
                      "grainMs spray granSpeed grainFade grainBlend sustainMotion partials noiseLevel snapC"),
    ("MOTOR · motor E", "azul", "grainPos grainShape grainDensity grainPitch grainReverse grainWidth grainCoherent grainSync"),
    ("MOTOR y DRONE MAKER · motor F", "turquesa", "droneStretch droneFreeze droneSize droneWidth droneCurveOn droneHarm droneHarmWidth droneTonal droneSpread "
                                                  "droneShift droneFollow droneSub2 droneSub1 droneFifth droneUp1 droneUp2"),
    ("MOTOR · LOOP y Slice", "azul", "playMode loopKind loopWarp loopSync loopBeats loopBpm loopAlgo loopPlay loopWinLen loopWinPos loopHitEnv sliceBy "
                                     "sliceDivision sliceSensitivity sliceStart sliceThru sliceFade sliceShot sliceShotPick sliceShotHold"),
    ("TIMBRE", "verde", "velBright bow relDark bits downsample mechType relNoise mechDown mechUp mechAdapt mechOn mechPerHit"),
    ("ENVOLVENTE", "naranja", "envMode envLock ampA ampCurve ampD ampS ampFade ampR velAmp velAttack punch"),
    ("VOZ · AFINACIÓN", "violeta", "polyMode glide transpose fine unison uniDetune uniBlend uniWidth"),
    ("SALIDA", "plata", "volume stereoWidth monoBass monoOut"),
    ("EDITAR (en SONIDO)", "azul", "endPos fadeIn fadeOut sampleGain normalize sampleAuto loopOn loopStart loopEnd loopXfade pitchEnvAmt pitchEnvTime"),
    ("FILTRO", "azul", "fltOn fltType fltSlope fltCircuit fltFreq fltRes fltDrive fltMorph fltHarmGain fltHarmRegion fltKey fltEnvAmt fltFollow fltFolAtk fltFolRel fltMix"),
    ("ENV 2", "naranja", "e2A e2D e2S e2R"),
    ("LFO 1, 2 y 3", "violeta", "lfo1Shape lfo1Rate lfo1Sync lfo1Div lfo1Retrig lfo1Smooth"),
    ("MACROS", "verde", "macro1"),
    ("EXPRESIÓN MIDI", "rosa", "atAmount bendRange vibDepth vibRate exprCC"),
    ("MATRIZ (cada una de las 16 filas)", "verde", "m1Src m1Dst m1Amt"),
    ("SIDECHAIN", "rosa", "scResponse scSens scAttack scRelease"),
    ("TONALIDAD", "violeta", "keySource keyRoot keyScale keySnap chordSnap liveTuning"),
    ("CHD", "violeta", "chdOn chdMode chdButtons chdPerStep chdType chd6 chd7 chdMaj7 chd9 chd11 chd13 chdOctave chdVoicing chdLead chdStrum "
                       "chdHumanize chdBass chdBassOct chdStrumDir"),
    ("ARPEGIADOR · SECUENCIADOR", "azul", "arpOn arpMode arpStyle seqDir arpRate arpOctaves arpSwing arpGate arpLatch arpChords arpSync arpBpm arpDensity"),
    ("FX · cadenas", "azul", "fxMainLevel fxBus1Send fxBus1Level fxBus1ToMain"),
    ("MASTER (en SALIDA)", "plata", "mstValveOn mstCircuit mstColour mstAmount mstCharacter mstOutput mstLimiter mstCeiling"),
    ("STEP FX", "rosa", "stepFxOn stepFxStart stepFxX stepFxY"),
    ("Encendido de las páginas", "plata", "secFilterMod secMatrix secChdSeq secFx"),
]
# El nombre que se ve en la ventana cuando no es el del parámetro (el del parámetro es el que ve el DAW).
EN_PANTALLA = {
    "velBright": "Brillo", "downsample": "Muestreo", "playMode": "ONE SHOT / LOOP", "loopWarp": "Warp (LOOP)", "loopSync": "Tempo del host",
    "loopPlay": "Play", "sliceThru": "Thru", "loopHitEnv": "Por golpe", "mechPerHit": "Por golpe (Mecanismo)", "mechType": "Tipo de Mecanismo",
    "mechOn": "On (Mecanismo)", "fltOn": "On (filtro)", "loopOn": "On (BUCLE)", "envLock": "Candado de ENVOLVENTE", "mstValveOn": "Válvula",
    "fxBus1Send": "Envío (BUS 1 y BUS 2)", "fxBus1Level": "Nivel (BUS 1 y BUS 2)", "fxBus1ToMain": "→ Main (BUS 1 y BUS 2)", "macro1": "Macro 1-4",
    "lfo1Shape": "Forma", "e2A": "Ataque (ENV 2)", "e2D": "Decay (ENV 2)", "e2S": "Sustain (ENV 2)", "e2R": "Release (ENV 2)",
    "scSens": "Sensibilidad", "scAttack": "Ataque (SIDECHAIN)", "scRelease": "Release (SIDECHAIN)", "mstCircuit": "Circuito (válvula)",
    "mstColour": "Color (válvula Denso)", "stepFxOn": "Encendido de STEP FX", "stepFxX": "XY: X", "stepFxY": "XY: Y",
    "secFilterMod": "Encendido de MOVIMIENTO", "secMatrix": "Encendido de MATRIZ", "secChdSeq": "Encendido de GENERADOR",
    "secFx": "Encendido de FX", "chdOn": "CHD",
}
# Los que no salen en la tabla porque repiten otro (LFO 2-3, Macro 2-4, filas 2-16, BUS 2).
REPETIDOS = re.compile(r"^(lfo[23]\w+|macro[234]|m([2-9]|1[0-6])(Src|Dst|Amt)|fxBus2\w+)$")


def referencia(ayuda: dict) -> str:
    por_id = {p["id"]: p for p in ayuda["parametros"]}
    usados, partes = set(), []
    for titulo, color, ids in GRUPOS:
        filas = []
        for i in ids.split():
            p = por_id[i]
            usados.add(i)
            nombre = EN_PANTALLA.get(i, p["nombre"])
            texto = html.escape(p["ayuda"]).replace("\n", "<br>")
            filas.append(f"<tr><td>{html.escape(nombre)}</td><td>{texto}</td></tr>")
        partes.append(f'<h3><span class="mod" style="background:var(--{color})"></span>{html.escape(titulo)}</h3>'
                      f'<table class="ref"><thead><tr><th>Control</th><th>Qué hace (tooltip)</th></tr></thead><tbody>{"".join(filas)}</tbody></table>')
    olvidados = [i for i in por_id if i not in usados and not REPETIDOS.match(i)]
    if olvidados:
        raise SystemExit(f"referencia: parámetros sin grupo: {olvidados}")
    efectos = []
    for fx in ayuda["efectos"]:
        filas = "".join(f"<tr><td>{html.escape(n)}</td><td>{html.escape(t)}</td></tr>" for n, t in fx["parametros"])
        efectos.append(f'<h4>{html.escape(fx["nombre"])}</h4><p>{html.escape(fx["ayuda"])}</p>'
                       f'<table class="ref"><tbody>{filas}</tbody></table>')
    partes.append('<h3><span class="mod" style="background:var(--azul)"></span>FX · los efectos</h3>' + "".join(efectos))
    return "\n".join(partes)


def escalas(ayuda: dict) -> str:
    nombres = next(p for p in ayuda["parametros"] if p["id"] == "keyScale")["opciones"].split("|")
    celdas = "".join(f"<li>{html.escape(n)}</li>" for n in nombres)
    return f'<ol style="columns:3;column-gap:8mm;font-size:9pt">{celdas}</ol>'


def secciones() -> dict:
    return json.loads((CAPTURAS / "secciones.json").read_text(encoding="utf-8"))


def rect_recorte(nombre: str, mapa: dict):
    captura, que = RECORTES[nombre]
    if isinstance(que, tuple):
        return captura, que
    cajas = [mapa[captura][k] for k in que if k in mapa[captura]]
    if not cajas:
        raise SystemExit(f"recorte {nombre}: {que} no está en {captura}")
    x0 = min(c[0] for c in cajas) - 4
    y0 = min(c[1] for c in cajas) - 4
    x1 = max(c[0] + c[2] for c in cajas) + 4
    y1 = max(c[1] + c[3] for c in cajas) + 4
    return captura, (max(0, x0), max(0, y0), min(DISENO[0], x1) - max(0, x0), min(DISENO[1], y1) - max(0, y0))


def recortar(mapa: dict):
    destino = CAPTURAS / "recortes"
    destino.mkdir(exist_ok=True)
    for nombre in RECORTES:
        captura, (x, y, w, h) = rect_recorte(nombre, mapa)
        im = Image.open(CAPTURAS / f"{captura}.png")
        s = im.width / DISENO[0]
        im.crop((round(x * s), round(y * s), round((x + w) * s), round((y + h) * s))).save(destino / f"{nombre}.png", optimize=True)


def colocar_marcas(texto: str, mapa: dict) -> str:
    """Cada <figure class="anotada"> con su <img>: las marcas se sitúan en % de la imagen, sobre el centro de su control."""
    def figura(m):
        bloque = m.group(0)
        src = re.search(r'<img[^>]*src="([^"]+)"', bloque).group(1)
        nombre = Path(src).stem
        if "recortes/" in src:
            captura, base = rect_recorte(nombre, mapa)
        else:
            captura, base = nombre, (0, 0, *DISENO)

        def marca(mm):
            cap, clave = mm.group(1).split(":", 1)
            caja = mapa.get(cap, {}).get(clave)
            if caja is None:
                raise SystemExit(f"marca: {clave} no está en la captura {cap}")
            cx = caja[0] + min(caja[2], 60) * (0.5 if caja[2] < 120 else 0.35)
            cy = caja[1] + min(caja[3], 40) * 0.5
            if clave.startswith("s:"):          # un panel: la marca, en su título
                cx, cy = caja[0] + 8, caja[1] + 12
            if clave == "tabs-bar":
                cx, cy = caja[0] + 6, caja[1] + caja[3] / 2
            left = (cx - base[0]) / base[2] * 100
            top = (cy - base[1]) / base[3] * 100
            return f'<span class="marca" style="left:{left:.2f}%;top:{top:.2f}%">{mm.group(2)}</span>'
        marcas = [marca(mm) for mm in re.finditer(r'<span class="marca" data-en="([^"]+)">([^<]+)</span>', bloque)]
        bloque = re.sub(r'\s*<span class="marca" data-en="[^"]+">[^<]+</span>', "", bloque)
        # las marcas, en % de la imagen sola (no de la figura con su pie)
        return re.sub(r'(<img[^>]*>)', lambda im: '<div class="lienzo">' + im.group(1) + "".join(marcas) + "</div>", bloque, count=1)
    return re.sub(r'<figure class="anotada">.*?</figure>', figura, texto, flags=re.S)


def insertar_svg(texto: str) -> str:
    def svg(m):
        contenido = (AQUI / m.group(1)).read_text(encoding="utf-8")
        contenido = re.sub(r"<\?xml[^>]*\?>", "", contenido)
        # Las clases de cada diagrama, con su propio prefijo: dentro de una misma página HTML, los <style> de todos los
        # SVG son globales y un .t de un diagrama pisaría el de otro.
        pre = re.sub(r"\W", "", Path(m.group(1)).stem) + "-"
        contenido = re.sub(r"(<style>.*?</style>)",
                           lambda st: re.sub(r"\.([A-Za-z][\w-]*)\s*\{", lambda c: f".{pre}{c.group(1)} {{", st.group(1)),
                           contenido, flags=re.S)
        contenido = re.sub(r'class="([^"]+)"', lambda c: 'class="' + " ".join(pre + k for k in c.group(1).split()) + '"', contenido)
        return contenido
    return re.sub(r"<!--#svg ([^ ]+)-->", svg, texto)


def limpio(fragmento: str) -> str:
    return html.unescape(re.sub(r"<[^>]+>", "", fragmento)).strip()


def entradas_indice(texto: str):
    """(nivel, id, número, título) de cada parte (separador), capítulo (h2.cap) y sección marcada (h3.toc)."""
    entradas = []
    patron = re.compile(r'<section class="separador[^"]*" id="([^"]+)"[^>]*>.*?<div class="num">([^<]*)</div>.*?<h1>(.*?)</h1>'
                        r'|<h2 class="cap" id="([^"]+)">(.*?)</h2>'
                        r'|<h3 class="toc" id="([^"]+)">(.*?)</h3>', re.S)
    for m in patron.finditer(texto):
        if m.group(1):
            entradas.append(("parte", m.group(1), m.group(2), limpio(m.group(3))))
        elif m.group(4):
            num = re.search(r'<span class="n">([^<]*)</span>', m.group(5))
            titulo = limpio(re.sub(r'<span class="n">[^<]*</span>', "", m.group(5)))
            entradas.append(("cap", m.group(4), num.group(1) if num else "", titulo))
        else:
            entradas.append(("sub", m.group(6), "", limpio(m.group(7))))
    return entradas


def escribir_indice(texto: str, paginas: dict) -> str:
    filas = []
    for nivel, ident, num, titulo in entradas_indice(texto):
        n = f'<span class="num">{num}</span>' if nivel == "parte" else (f"{num}  " if num else "")
        filas.append(f'<li class="{nivel}"><a href="#{ident}"><span class="t">{n}{html.escape(titulo)}</span>'
                     f'<span class="puntos"></span><span class="pg">{paginas.get(ident, "")}</span></a></li>')
    return texto.replace("<!--INDICE-->", "\n".join(filas))


def imprimir(html_path: Path, pdf_path: Path):
    pdf_path.unlink(missing_ok=True)
    subprocess.run([str(CHROME), "--headless=new", "--disable-gpu", "--no-pdf-header-footer", "--generate-pdf-document-outline",
                    "--run-all-compositor-stages-before-draw", "--virtual-time-budget=4000",
                    f"--print-to-pdf={pdf_path}", html_path.as_uri()], check=True, capture_output=True)
    if not pdf_path.exists():
        raise SystemExit(f"Chrome no escribió {pdf_path}")


def paginas_de_enlaces(pdf_path: Path, ids: list) -> dict:
    """La página (empezando en 1) a la que lleva cada enlace del índice, en el orden de ids."""
    doc = pymupdf.open(pdf_path)
    destinos = []
    for p in doc:
        for l in p.get_links():
            if l.get("kind") in (pymupdf.LINK_GOTO, pymupdf.LINK_NAMED) and l.get("page", -1) >= 0:
                destinos.append((p.number, l["from"].y0, l["page"] + 1))
        if len(destinos) >= len(ids):
            break
    destinos.sort()
    return {ident: d[2] for ident, d in zip(ids, destinos)}


def es_oscura(pagina) -> bool:
    pix = pagina.get_pixmap(matrix=pymupdf.Matrix(0.05, 0.05))
    r, g, b = pix.pixel(1, 1)[:3]
    return r + g + b < 120


def acabar(pdf_tmp: Path, pdf_final: Path, nombre_doc: str, asunto: str, entradas: list, paginas: dict):
    doc = pymupdf.open(pdf_tmp)
    # capítulo vigente en cada página
    capitulos = sorted((paginas[i], f"{num}  {t}".strip() if num else t) for nivel, i, num, t in entradas if nivel == "cap" and i in paginas)
    fuente = pymupdf.Font(fontfile=str(FUENTE))
    for p in doc:
        if p.number == 0 or es_oscura(p):
            continue
        p.wrap_contents()        # Chrome deja su transformación abierta: sin esto la cabecera sale diminuta
        cap = ""
        for pg, t in capitulos:
            if pg <= p.number + 1:
                cap = t
        ancho = p.rect.width
        y = 13.5 * 72 / 25.4
        tw = pymupdf.TextWriter(p.rect)
        tw.append((17 * 72 / 25.4, y), nombre_doc.upper(), font=fuente, fontsize=6.6)
        if cap and not cap.startswith("Contenido"):
            w = fuente.text_length(cap, fontsize=7.2)
            tw.append((ancho - 17 * 72 / 25.4 - w, y), cap, font=fuente, fontsize=7.2)
        tw.write_text(p, color=(0.545, 0.58, 0.65))
        p.draw_line((17 * 72 / 25.4, y + 4), (ancho - 17 * 72 / 25.4, y + 4), color=(0.87, 0.89, 0.92), width=0.5)
    # marcadores: partes y capítulos (los de Chrome repiten cada título suelto)
    toc = []
    for nivel, ident, num, t in entradas:
        if ident not in paginas:
            continue
        if nivel == "parte":
            toc.append([1, f"{t}", paginas[ident]])
        elif nivel == "cap":
            toc.append([2 if any(e[0] == "parte" for e in entradas) else 1, f"{num}. {t}" if num else t, paginas[ident]])
    doc.set_toc(toc)
    doc.set_metadata({"title": nombre_doc.replace(" · ", " — "), "author": "Blackpanda", "subject": asunto,
                      "keywords": "Reanima, sampler, sintetizador, manual, Blackpanda", "creator": "docs/manual/construir.py",
                      "producer": "Chrome + PyMuPDF"})
    doc.subset_fonts()
    doc.save(pdf_final, garbage=3, deflate=True)


def comprobar(pdf_final: Path, revisar: bool) -> list:
    avisos = []
    doc = pymupdf.open(pdf_final)
    texto = "".join(p.get_text() for p in doc)
    if len(texto) < 2000:
        avisos.append("casi no hay texto buscable")
    for p in doc:
        for l in p.get_links():
            if l.get("kind") == pymupdf.LINK_GOTO and not (0 <= l.get("page", -1) < doc.page_count):
                avisos.append(f"pág. {p.number + 1}: enlace roto")
        if p.number > 0 and not es_oscura(p) and len(p.get_text().strip()) < 40 and not p.get_images():
            avisos.append(f"pág. {p.number + 1}: casi vacía")
    fuentes = {f[3] for p in doc for f in p.get_fonts()}
    if not any("Segoe" in f for f in fuentes):
        avisos.append(f"Segoe UI no está incrustada: {fuentes}")
    if revisar:
        carpeta = SALIDA / "paginas" / pdf_final.stem
        carpeta.mkdir(parents=True, exist_ok=True)
        for p in doc:
            p.get_pixmap(dpi=70).save(carpeta / f"{p.number + 1:03d}.png")
    print(f"{pdf_final.name}: {doc.page_count} páginas, {len(texto)} caracteres buscables, fuentes {sorted(fuentes)}")
    return avisos


def contraste():
    def lum(h):
        c = [int(h[i:i + 2], 16) / 255 for i in (1, 3, 5)]
        c = [x / 12.92 if x <= 0.03928 else ((x + 0.055) / 1.055) ** 2.4 for x in c]
        return 0.2126 * c[0] + 0.7152 * c[1] + 0.0722 * c[2]
    css = (AQUI / "estilo.css").read_text(encoding="utf-8")
    malos = []
    for nombre, valor in re.findall(r"--([a-z-]+-t|ink|ink-soft): (#[0-9a-f]{6})", css):
        r = (1.05) / (lum(valor) + 0.05)
        if r < 4.5:
            malos.append(f"{nombre} {valor}: {r:.2f}:1")
    return malos


def construir(clave: str, revisar: bool):
    fuente_html, nombre_pdf, nombre_doc, asunto = DOCUMENTOS[clave]
    mapa = secciones()
    texto = (AQUI / fuente_html).read_text(encoding="utf-8")
    texto = insertar_svg(colocar_marcas(texto, mapa))
    ayuda = json.loads((CAPTURAS / "ayuda.json").read_text(encoding="utf-8"))
    texto = texto.replace("<!--#referencia-->", referencia(ayuda)).replace("<!--#escalas-->", escalas(ayuda))
    entradas = entradas_indice(texto)
    SALIDA.mkdir(exist_ok=True)
    html_tmp = AQUI / f"_{clave}.html"          # junto a estilo.css y capturas/, para que las rutas sigan valiendo
    pdf1 = SALIDA / f"{clave}_1.pdf"
    try:
        # primera pasada: el índice con números provisionales del mismo ancho
        html_tmp.write_text(escribir_indice(texto, {e[1]: "00" for e in entradas}), encoding="utf-8")
        imprimir(html_tmp, pdf1)
        paginas = paginas_de_enlaces(pdf1, [e[1] for e in entradas])
        html_tmp.write_text(escribir_indice(texto, paginas), encoding="utf-8")
        pdf2 = SALIDA / f"{clave}_2.pdf"
        imprimir(html_tmp, pdf2)
        if paginas_de_enlaces(pdf2, [e[1] for e in entradas]) != paginas:
            print("aviso: los números de página cambiaron entre pasadas")
    finally:
        html_tmp.unlink(missing_ok=True)
    final = AQUI / nombre_pdf
    acabar(pdf2, final, nombre_doc, asunto, entradas, paginas)
    return comprobar(final, revisar)


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    revisar = "--revisar" in sys.argv
    recortar(secciones())
    avisos = contraste()
    for clave in (args or DOCUMENTOS.keys()):
        if (AQUI / DOCUMENTOS[clave][0]).exists():
            avisos += construir(clave, revisar)
    for a in avisos:
        print("AVISO:", a)
    return 1 if avisos else 0


if __name__ == "__main__":
    sys.exit(main())
