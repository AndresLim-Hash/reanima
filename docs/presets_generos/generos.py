# -*- coding: utf-8 -*-
"""Presets por géneros del ARP · SEQ de Reanima (17-12-2026). Fuente única de:
  - Source/PatternPresetsGeneros.inc   (python generos.py inc)
  - los audios de escucha              (python generos.py audio <carpeta>)
  - la revisión de duplicados          (python generos.py revisar)
Investigación: docs/presets_generos/PROPUESTA.md (BeatShuffler + fuentes externas).

Pasos (16 como máximo, una letra por paso):
  X acento (vel 120) · x normal (95) · g fantasma (45) · . silencio · 2/3/4 golpe de 95 con esa Repetición
Notas: grados de la tonalidad (0 = la tecla pulsada / la tónica). Cada carril tiene su longitud (la de su lista):
carriles de distinta longitud se desfasan, y así un patrón de un compás cambia de un compás al siguiente.
Swing en % de Reanima (100 = tresillo; 30 ≈ 55 % de una MPC). El tempo de cada género es orientativo: los presets
siguen el del proyecto.
Papeles: bajo y melodía y golpe van al Secuenciador; acordes al Arpegiador con estilo Acorde (el acorde que tocas).
"""
import math, os, random, re, sys, wave

RATES = {"1/2": ("A2", 2.0), "1/4": ("A4", 1.0), "1/8": ("A8", 0.5), "1/8T": ("A8T", 1 / 3), "1/16": ("A16", 0.25), "1/16T": ("A16T", 1 / 6), "1/32": ("A32", 0.125)}
ROLE_ORDER = {"bajo": 0, "acordes": 1, "melodia": 2, "golpe": 3}

GENRES = []      # (grupo, nombre, bpm, swing por defecto, batería de escucha)
PRESETS = []
_g = None

def genre(group, name, bpm, swing, beat, tempo):
    global _g
    _g = dict(group=group, name=name, bpm=bpm, swing=swing, beat=beat, tempo=tempo)
    GENRES.append(_g)

def P(role, name, steps, why, rate="1/16", notes=None, oct=None, gates=None, gate=0.5, swing=None, chance=None, bpm=None):
    PRESETS.append(dict(group=_g["group"], cat=_g["name"], role=role, name=name, steps=steps.replace(" ", ""), rate=rate,
                        notes=notes or [0], oct=oct or [0], gates=gates or [gate], swing=_g["swing"] if swing is None else swing,
                        chance=chance or [1.0], bpm=bpm or _g["bpm"], why=why, tempo=_g["tempo"]))

def at(n, **kv):
    """Una lista de n ceros con valores en algunos pasos: at(16, s6=4, s12=-2) (pasos contados desde 0)."""
    v = [0] * n
    for k, x in kv.items():
        v[int(k[1:])] = x
    return v

def octs(n, base, **kv):
    v = [base] * n
    for k, x in kv.items():
        v[int(k[1:])] = x
    return v

# ===============================================================================================================
# Baterías de escucha (sólo para los audios; no son parte de los presets). K kick, S caja/palmas, H hat, O abierto
BEATS = {
    "dembow":    dict(K="X...X...X...X...", S="...X..X....X..X.", H="x.x.x.x.x.x.x.x."),
    "funk":      dict(K="X..X..X...X..X..", S="....X..x..x.X...", H="x.xx.x.xx.x.xx.x"),
    "moomba":    dict(K="X...X...X...X...", S="...x..x.x..x..x.", O="..x...x...x...x."),
    "trap":      dict(K="X.....x...X.....", S="........X.......", H="x.x.x.x.x.x.x.x."),
    "boombap":   dict(K="X......XX.....x.", S="....X.......X...", H="x.x.x.x.x.x.x.x.", swing=30),
    "drill":     dict(K="X......x..x.....", S="........X.......", H="x..x..x.x..x..x."),
    "jersey":    dict(K="X...X...X..X..X.", S="....X.......X...", H="x.x.x.x.x.x.x.x."),
    "dancehall": dict(K="X..x....X..x....", S="....X.......X...", H="x.x.x.x.x.x.x.x."),
    "afrobeats": dict(K="X.....x.X.......", S="....X.......X...", H="gxgxgxgxgxgxgxgx", swing=15),
    "amapiano":  dict(K="X...X...X...X...", S="....X.......X...", H="gxXxgxXxgxXxgxXx", swing=25),
    "house":     dict(K="X...X...X...X...", S="....X.......X...", O="..x...x...x...x."),
    "techhouse": dict(K="X...X...X...X...", S="....X.......X...", H="xxXxxxXxxxXxxxXx", O="..x...x...x...x.", swing=10),
    "afrohouse": dict(K="X...X...X...X...", S="....X.......X...", H="xxxxxxxxxxxxxxxx"),
    "melodic":   dict(K="X...X...X...X...", S="....X.......X...", H="..x...x...x...x."),
    "techno":    dict(K="X...X...X...X...", H="..x...x...x...x."),
    "garage":    dict(K="X.........X.....", S="....X.......X...", H="..xx..x...x...xx", O="..............x.", swing=45),
    "bassline":  dict(K="X...X...X...X...", S="....X.......X...", H="...x...x...x...x"),
    "electro":   dict(K="X.....x...x..x..", S="....X.......X...", H="x.xxx.xxx.xxx.xx"),
    "dnb":       dict(K="X.........X.....", S="....X.......X...", H="x.x.x.x.x.x.x.x."),
}

# ===============================================================================================================
# URBANO
genre("Urbano", "Reggaetón y dembow", 94, 0, "dembow", "88–100 BPM; el dembow dominicano, 115–135")
P("golpe", "Caja del dembow", "...X..x....X..x.", gate=0.4,
  why="La caja en 3-3-2 sobre el kick a negras: la firma del reguetón. Carga un golpe de caja o de aro.")
P("golpe", "Dembow dominicano", "...X..xx...X..x2", gate=0.35, bpm=126,
  why="El dembow de República Dominicana: la misma célula, más rápida y más llena, con un redoble al final.")
P("golpe", "Kick old school", "X..xX...X..xX...", gate=0.5, bpm=92,
  why="El bombo del reguetón de principios de los 2000, con la anacrusa antes del 1 y del 3.")
P("bajo", "Bajo a negras de perreo", "X...x...x...x...", notes=at(16, s12=-2), oct=[-1], gate=0.9,
  why="Un 808 largo que pisa el kick a negras y cambia de nota en el último tiempo: el bajo del perreo actual.")
P("bajo", "Bajo sincopado con octava", "X.....x.X.....x.", notes=at(16, s8=-2, s14=-2), oct=octs(16, -1, s6=0), gate=0.7, bpm=96,
  why="El bajo deja huecos y salta a la octava en el contratiempo del 2: el reguetón más moderno.")
P("acordes", "Stabs en la caja", "...x..x....x..x.", gate=0.3,
  why="Acordes cortos justo donde suena la caja del dembow, como el piano o la guitarra que la doblan.")
P("melodia", "Gancho en 3-3-2", "x..x..x.x.x.x...", notes=at(16, s0=4, s3=2, s8=-1), gate=0.45,
  why="Una frase corta que cae por la escala en 3-3-2 y responde con dos notas: un gancho de pluck.")
P("golpe", "Dembow con fantasmas al azar", "...X..xg..gX..xg", chance=[1, 1, 1, 1, 1, 1, 1, 0.4, 1, 1, 0.4, 1, 1, 1, 1, 0.5], gate=0.35,
  why="La caja del dembow con golpes fantasma que solo suenan a veces: cada compás es un poco distinto.")

genre("Urbano", "Baile funk", 140, 0, "funk", "130–150 BPM")
P("golpe", "Tamborzão", "X..X..X...X..X..", gate=0.5,
  why="El tamborzão del funk carioca: el kick grave de surdo en 1, 4, 7, 11 y 14. Carga un kick o un tambor grave.")
P("golpe", "Atabaque a contratiempo", "x.Xx.x.Xx.x.Xx.x", notes=[0, 0, 4, 0, 0, 4, 0, 4], gate=0.3,
  why="La percusión de atabaque que rellena el tamborzão, con dos alturas (grave y agudo) que se cruzan con el compás.")
P("golpe", "Caja del tamborzão", "....X..x..x.X...", gate=0.4,
  why="La caja del funk: en el 2 y el 4 con dos golpes entre medias que empujan.")
P("golpe", "Beat bruxaria", "X..X......X..X..", gate=0.6, bpm=135,
  why="El funk bruxaria: el mismo pulso de surdo con mucho más hueco, oscuro y repetitivo.")
P("bajo", "Sub del tamborzão", "X..x..x..x......", notes=at(16, s6=1, s9=-1), oct=[-1], gate=0.8,
  why="Un sub saturado que sigue la primera mitad del tamborzão y contesta con otra nota en el 3.")
P("bajo", "Grave de mandelão", "X..x....X..x..x.", oct=octs(16, -1, s3=0, s11=0), gate=0.5, bpm=145,
  why="El mandelão de São Paulo: graves cortos con saltos de octava que rebotan contra el kick.")
P("acordes", "Stab de funk carioca", "x.......x...x...", gate=0.3,
  why="Golpes de acorde secos en el 1, el 3 y su contratiempo: el sinte que marca el ritmo con el MC.")
P("melodia", "Corneta", "x.x.x...x.x.x.x.", notes=[4, 4, 5, 4, 4, 4, 2, 0], gate=0.35,
  why="Una figura repetida y chillona en corcheas, como las cornetas y los sintes del funk de favela.")

genre("Urbano", "Latin club y moombahton", 108, 0, "moomba", "moombahton 105–112 BPM; guaracha y latin house, 120–130")
P("golpe", "Caja de moombahton", "...x..x.x..x..x.", gate=0.35,
  why="El dembow tocado despacio y a negras: la caja del moombahton, entre el reguetón y el house.")
P("bajo", "Bajo de moombahton", "X.....xX..x.....", notes=at(16, s7=-2, s10=-1), oct=[-1], gate=0.7,
  why="Un bajo pesado y lento que contesta al kick con dos notas en el medio del compás.")
P("golpe", "Percusión de aleteo", "X.xX.xxX.xX.xxX.", notes=[0, 0, 4, 0, 0, 4, 0, 0, 4, 0, 0, 4, 0, 0, 4, 0], gate=0.25, bpm=126,
  why="La percusión tribal de la guaracha de Medellín: semicorcheas con dos alturas y acentos en grupos de tres. Fuentes de ritmo escasas: aproximado.")
P("golpe", "Kick de guaracha", "X...X...X...X.xx", gate=0.4, bpm=126,
  why="El kick a negras de la guaracha y el latin club, con dos golpes que llaman al compás siguiente.")
P("bajo", "Tumbao de latin house", "......x.....x..x", notes=at(16, s6=4), oct=[-1], gate=0.9, bpm=124,
  why="El tumbao de la salsa: la quinta en el contratiempo del 2 y la tónica en el 4, anticipando el compás.")
P("acordes", "Acordes en clave 3-2", "x..x..x...x.x...", gate=0.35, bpm=124,
  why="El acorde en las cinco notas de la clave de son comprimida en un compás: el piano del latin house.")
P("melodia", "Llamada de trompeta", "x.x.x.....x.x...", notes=[4, 4, 4, 5, 4, 4, 4, 2], gate=0.4, bpm=126,
  why="Una llamada de metales que se repite y contesta, como las trompetas samplerizadas del latin club.")

genre("Urbano", "Trap", 140, 0, "trap", "130–160 BPM (se siente a medio tiempo)")
P("golpe", "Hats con redobles", "xxx2xxx3xx2xxx34", rate="1/8", gate=0.3,
  why="Hats a corcheas con redobles de semicorchea, tresillo y fusa: dos compases sin pisar el compás.")
P("golpe", "Hats en tresillo", "Xxx Xxx Xx3 Xxx", rate="1/8T", gate=0.3,
  why="Los hats en tresillo de corchea que marcan el flow de tresillo del trap, con un redoble en el tercer tiempo.")
P("golpe", "Kick de trap", "X.....x...X.....", gate=0.6,
  why="El bombo del trap: el 1, un golpe antes de la caja y otro después.")
P("bajo", "808 largo", "X.........x..x..", notes=at(16, s10=-2, s13=-1), oct=[-1], gate=1.9,
  why="Un 808 que se alarga casi dos pasos y baja dos grados en el golpe del contratiempo del 3.")
P("bajo", "808 que rebota", "X..x......X.x...", oct=octs(16, 0, s0=-1, s10=-1), gate=0.8,
  why="El 808 salta a la octava aguda tras cada golpe largo: el rebote del trap.")
P("melodia", "Melodía oscura", "x..x..x.x.......", notes=at(16, s0=7, s3=5, s6=4, s8=2), gate=0.9,
  why="Cuatro notas que bajan y medio compás de silencio, el espacio que deja la voz en el trap.")
P("acordes", "Stabs de rage", "x.x..x.x..x.x...", gate=0.25, bpm=150,
  why="Acordes muy cortos y sincopados, los sintes saturados del rage (más rápido, 145–160 BPM).")
P("golpe", "Hats de bounce", "xxxxxxxx22xxxx22", gate=0.3,
  why="Semicorcheas seguidas con dos redobles de fusa al final de cada medio compás.")

genre("Urbano", "Hip-hop", 90, 30, "boombap", "80–98 BPM, swing de semicorcheas")
P("bajo", "Bajo de boom bap", "X.......X.x.....", notes=at(16, s8=-2, s10=-1), oct=[-1], gate=2.0,
  why="Un bajo de pocas notas, largas, que se apoya en el kick y deja respirar la caja; swing de MPC.")
P("bajo", "Bajo de west coast", "X..x..x...x.....", notes=at(16, s3=2, s6=4, s10=-2), oct=[-1], gate=0.6, swing=20, bpm=94,
  why="Un sub que se mueve por la escala con el kick sincopado del g-funk de la costa oeste.")
P("acordes", "Piano de boom bap", "x......x.x......", gate=0.6, swing=35,
  why="Un acorde de piano cortado del disco y repetido en tres golpes, como un sample troceado en la MPC.")
P("acordes", "Acordes de lo-fi", "x.x.", rate="1/4", gate=1.9, swing=0, bpm=82,
  why="Dos acordes de blanca por compás, lentos y apagados: el colchón del lo-fi hip-hop.")
P("melodia", "Muestra con swing", "x.x...xx..x.x...", notes=at(16, s0=4, s2=2, s6=0, s7=2, s10=-1, s12=0), gate=0.6, swing=55,
  why="Una frase de sample con un swing muy suelto, que se atrasa como en los beats de MPC.")
P("golpe", "Caja perezosa", "....X...g...X..g", gate=0.4,
  why="La caja en 2 y 4 con dos fantasmas atrasados por el swing: el bombeo del boom bap.")
P("golpe", "Hats de MPC", "XgxgXgxgXgxgXgxg", gate=0.25, swing=55,
  why="Hats a semicorcheas con acentos en cada tiempo y swing alto: es el swing el que hace el groove.")
P("golpe", "Kick de boom bap", "X......XX.....x.", gate=0.5,
  why="El bombo del boom bap: el 1, el doble golpe en medio y una anacrusa antes de volver.")

genre("Urbano", "Drill", 142, 0, "drill", "138–145 BPM (UK y Nueva York, a medio tiempo)")
P("golpe", "Hats de drill", "x..x..x.x..x..3.", gate=0.3,
  why="Los hats en 3-3-2 del drill, con un tresillo rápido al final del compás.")
P("golpe", "Caja de drill en dos compases", "....X........gX.", rate="1/8", gate=0.6,
  why="La caja del drill a medio tiempo en dos compases: en el 3 del primero y adelantada al 4 del segundo, con un fantasma.")
P("golpe", "Kick deslizado", "X......x..x...x.", gate=0.6,
  why="El kick del drill: tras el 1, dos golpes que se descuelgan del tiempo.")
P("bajo", "808 que se desliza", "X.......x..x....", notes=at(16, s8=-1, s11=-3), oct=[-1], gate=1.4,
  why="El 808 del drill cambia de grado en cada golpe y se alarga, como si se deslizara entre notas.")
P("bajo", "808 de Nueva York", "X..x....x.x.....", oct=octs(16, -1, s3=0, s10=0), notes=at(16, s8=-2), gate=0.7,
  why="El drill de Nueva York: el 808 rebota a la octava y la línea es más corta y movida.")
P("melodia", "Piano oscuro en tresillo", "x.xx.xx.x...", rate="1/8T", notes=[4, 0, 3, 2, 0, 2, 1, 0, -1, 0, 0, 0], gate=0.8,
  why="Una melodía menor en tresillos de corchea que baja paso a paso: el piano siniestro del drill.")
P("melodia", "Cuerdas de drill", "x.....x.", rate="1/8", notes=[0, 0, 0, 0, 0, 0, 1, 0], gate=2.0,
  why="Notas de cuerda largas en 3-3-2 que rozan el grado vecino y vuelven: tensión de película.")
P("acordes", "Stabs de drill", "x.....x..x......", gate=0.3,
  why="Pocos golpes de acorde, secos, que dejan sitio a los hats y al 808.")

genre("Urbano", "Jersey club", 140, 0, "jersey", "130–145 BPM")
P("golpe", "Los cinco kicks", "X...X...X..X..X.", gate=0.4,
  why="Los cinco kicks por compás del jersey club: 1, 5, 9, 12 y 15. Carga un kick.")
P("golpe", "Kicks con redoble", "X...X...X..X.2X3", gate=0.35,
  why="Los cinco kicks con redobles al final: el jersey más nervioso.")
P("golpe", "Muelle de cama", "..x...x....x.x.x", gate=0.3,
  why="El sample que rebota (el famoso muelle de cama) entre los kicks, con un remate al final.")
P("golpe", "Palmas de jersey", "....X.......X.xx", gate=0.3,
  why="Palmas en 2 y 4 con dos golpes rápidos que empujan al compás siguiente.")
P("bajo", "Bajo en los cinco golpes", "X...X...X..X..X.", notes=at(16, s8=4, s11=2), oct=[-1], gate=0.4,
  why="El bajo toca los cinco golpes del kick y cambia de nota en la segunda mitad.")
P("melodia", "Voz troceada de jersey", "x.x.x..2x.x.x..2", notes=[0, 0, 2, 0, 0, 0, 0, 4], gate=0.3,
  why="Una voz cortada en trozos con un redoble que tartamudea al final de cada medio compás.")
P("acordes", "Stabs de jersey", "x..x..x.....x.x.", gate=0.25,
  why="Acordes picados en 3-3 y un golpe en el 4: el sinte que acompaña a los kicks.")

genre("Urbano", "Dancehall", 96, 0, "dancehall", "85–105 BPM")
P("golpe", "Kick de dancehall", "X..x....X..x....", gate=0.5,
  why="El bombo del dancehall: dos grupos de golpe y respuesta a la semicorchea.")
P("golpe", "Aro de dancehall", "....X.x.....X..x", gate=0.3,
  why="El aro en 2 y 4 con golpes sueltos alrededor, el que cruza el riddim.")
P("golpe", "Hats con swing de corchea", "xXxXxXxX", rate="1/8", gate=0.3, swing=40,
  why="Hats a corcheas con el contratiempo acentuado y swing de corchea, el balanceo del dancehall.")
P("bajo", "Bajo de riddim", "X..x..x.....x...", notes=at(16, s6=4, s12=2), oct=[-1], gate=0.6,
  why="El bajo del riddim: grave, en síncopas, y vuelve a la tónica al empezar.")
P("bajo", "Bajo de dancehall moderno", "X..x..x...xx....", notes=at(16, s10=-2, s11=-1), oct=[-1], gate=0.5,
  why="Un bajo más corto y moderno, con dos golpes seguidos que suben hacia el compás siguiente.")
P("acordes", "Doble stab a contratiempo", "..xx..x...xx..x.", gate=0.25,
  why="Acordes cortos en el contratiempo, a veces doblados: el teclado del dancehall.")
P("melodia", "Melodía de riddim", "x.xx.x..", rate="1/8", notes=[0, 2, 4, 2, 0, 0, 0, 0], gate=0.6, swing=35,
  why="Una frase corta con swing de corchea que se repite como un riddim.")

genre("Urbano", "Afrobeats", 106, 15, "afrobeats", "98–115 BPM")
P("golpe", "Kick de afrobeats", "X.....x.X.......", gate=0.5,
  why="El kick del afrobeats: el 1, el contratiempo del 2 y el 3, nunca a negras.")
P("golpe", "Shaker de afrobeats", "gxgxgxgxgxgxgxgx", gate=0.25,
  why="El shaker continuo a semicorcheas, más fuerte en cada contratiempo: casi no se oye, pero lleva el groove.")
P("golpe", "Campana en clave", "x.x...x.....x.x.", gate=0.3,
  why="La campana en una clave de 3-2 en un compás (1, su contratiempo, el del 2, el 4 y su contratiempo).")
P("golpe", "Conga de llamada", "..x..x.x..x..xx.", notes=[0, 0, 4, 0, 0, 4, 0, 0, 0, 0, 4, 0, 0, 0, 4, 0], gate=0.3,
  why="Una conga con dos alturas que pregunta y responde por encima del kick.")
P("bajo", "Bajo de afrobeats", "X.....x.X..x....", notes=at(16, s6=2, s11=4), oct=[-1], gate=0.6,
  why="El bajo sigue al kick y añade una nota en el contratiempo del 3 que sube hacia la quinta.")
P("bajo", "Bajo que responde", "X.....x.X..x..x.", notes=[0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 0, 4], oct=[-1], gate=0.5,
  why="Las notas van en 12 pasos contra 16 de ritmo: el bajo contesta distinto cada compás y se repite a los tres.")
P("acordes", "Guitarra de afropop", "x..x.x..x..x.x..", gate=0.25,
  why="Acordes picados y entrecortados como la guitarra limpia del afropop.")
P("melodia", "Gancho de afrobeats", "x.x..x.x..x.....", notes=at(16, s0=4, s2=2, s5=4, s7=5, s10=4), gate=0.5,
  why="Un gancho alegre que da vueltas a la quinta, la melodía de sinte o de flauta del afrobeats.")

genre("Urbano", "Amapiano", 112, 25, "amapiano", "108–115 BPM, con swing")
P("bajo", "Log drum base", "X..x...x..x..x..", notes=at(16, s3=4, s13=2), oct=[-1], gate=0.4,
  why="El log drum en los pasos 1, 4, 8, 11 y 14 contra el kick a negras, con swing.")
P("bajo", "Log drum que responde", "X..x...x..x..x.x", notes=[0, 0, 0, 4, 0, 0, 0, 2, 0, 0, 0, 7], oct=[-1], gate=0.4,
  why="Las notas van en 12 pasos contra 16 de ritmo: la frase cambia cada compás y vuelve a empezar a los tres.")
P("bajo", "Log drum con deslizamiento", "X..x..x.x2...x..", notes=at(16, s6=4, s9=2), oct=octs(16, -1, s3=0, s10=0), gate=0.5,
  why="Saltos de octava y un golpe doble: el log drum más juguetón.")
P("bajo", "Log drum con redoble", "X..x...x..x..x3.", notes=at(16, s7=2, s14=4), oct=[-1], gate=0.35,
  why="El log drum de siempre con un redoble en tresillo al final que lleva al compás siguiente.")
P("golpe", "Shaker de amapiano", "gxXxgxXxgxXxgxXx", gate=0.25,
  why="El shaker a semicorcheas con el acento en el contratiempo, siempre con swing.")
P("acordes", "Piano en contratiempo", "..x..x....x..x..", gate=0.5,
  why="Acordes de piano con séptimas en contratiempos, el piano jazzístico que da nombre al género. Mejor con acordes de séptima.")
P("golpe", "Percusión de llamada", "..x...x..x...xx.", chance=[1] * 13 + [0.6, 0.6, 1], gate=0.3,
  why="Una percusión que entra a contratiempo y a veces remata al final, como los aros y las congas.")
P("melodia", "Melodía de flauta", "x.......", rate="1/8", notes=at(16, s0=4, s8=2), oct=[1], gate=2.0,
  why="Una nota larga y aguda por compás que cambia en el segundo: las flautas y silbidos del amapiano.")

# ===============================================================================================================
# ELECTRÓNICA
genre("Electrónica", "House y deep house", 122, 0, "house", "118–125 BPM")
P("bajo", "Bajo de deep house", "X......x.x....x.", notes=at(16, s7=2, s9=-1, s14=-2), oct=[-1], gate=0.7, swing=15,
  why="Un bajo redondo y melódico que se mueve entre los kicks, con un poco de swing.")
P("bajo", "Órgano de Chicago", "x.x..x.x..x.x..x", oct=octs(16, -1, s2=0, s7=0, s12=0), gate=0.3,
  why="El bajo de órgano saltarín del house de Chicago y de Nueva York, con octavas.")
P("acordes", "Acordes de deep house", "x..x...x", rate="1/8", gate=2.0, swing=20,
  why="Acordes largos de séptima y novena en el 1, el contratiempo del 2 y el del 4: el colchón del deep house.")
P("acordes", "Piano house", ".x.x..x...x...x.", gate=0.6,
  why="El piano de los 90 en golpes a contratiempo, siempre empujando la armonía hacia delante.")
P("melodia", "Gancho de vocal house", "x.x.x...x.x..x..", notes=at(16, s0=4, s2=4, s4=5, s8=4, s10=2, s13=0), gate=0.6,
  why="Una frase cantable que se repite y cae a la tónica, como un estribillo de vocal house.")
P("golpe", "Hats de Chicago", "xx.xxx.xxx.xxx.x", gate=0.2,
  why="Semicorcheas de hat con huecos en los contratiempos, donde suena el hat abierto: el jack de Chicago.")
P("golpe", "Shaker de deep house", ".x.....x.x......", gate=0.3, swing=15,
  why="Pocos golpes de shaker, sueltos y con swing: el aire del deep house.")
P("golpe", "Palmas con anacrusa", "....X.......X..x", gate=0.35,
  why="Palmas en 2 y 4 con un golpe al final que llama al compás siguiente.")

genre("Electrónica", "Tech house", 126, 10, "techhouse", "124–128 BPM")
P("bajo", "Bajo rodante", "..Xx..xx..Xx..x.", oct=octs(16, -1, s3=0, s11=0), gate=0.3,
  why="Semicorcheas que esquivan el kick y suben a la octava a veces: el bajo que tira del tech house.")
P("bajo", "Bajo de una nota", ".x.x..x..x.x..x.", oct=[-1], gate=0.25,
  why="Una sola nota muy corta en síncopas: todo el groove está en dónde cae.")
P("bajo", "Bajo con salto al final", "..x...x...x..xXx", notes=at(16, s13=2, s14=4, s15=2), oct=[-1], gate=0.35,
  why="Contratiempos y, al final del compás, tres notas que suben y vuelven: la vuelta antes del 1.")
P("acordes", "Stab de un golpe", ".......x......x.", gate=0.2,
  why="Un acorde cortísimo en dos sitios del compás: el stab que se deja en el eco.")
P("melodia", "Corte de voz", "x.xx..x.x..x....", notes=at(16, s2=2, s8=4, s11=2), gate=0.3,
  why="Notas cortadas como un chop de voz: frase de medio compás y silencio.")
P("golpe", "Percusión sincopada", "..x..x....x..x.x", gate=0.3,
  why="Una conga o un aro en síncopas que rellenan los huecos entre el kick y los hats.")
P("golpe", "Palmas con fantasma", "....X..g....X.g.", gate=0.4,
  why="Las palmas en 2 y 4 con un golpe fantasma antes: el empuje del tech house.")
P("golpe", "Hat de tech house", "xxXxxxXxxxXxxxXx", gate=0.2,
  why="Hats a semicorcheas con el acento en el contratiempo y un swing ligero.")

genre("Electrónica", "Afro house", 122, 10, "afrohouse", "118–125 BPM")
P("golpe", "Conga en tres contra cuatro", "x..x..x..x..x..x", notes=[0, 4, 0, 4, 0], gate=0.3,
  why="Una conga cada tres semicorcheas sobre el compás de cuatro, y el tono en ciclo de cinco: el pulso cruzado de la música africana.")
P("golpe", "Percusión tribal", "x.x.x.xxx.x.x.xx", notes=[0, 0, 4, 0, 0, 0, 4, 4, 0, 0, 4, 0, 0, 0, 4, 4], gate=0.3,
  why="Tambores grave y agudo que se alternan con dobles al final de cada medio compás.")
P("golpe", "Campana de doce", "x.x.xx.x.x.x", rate="1/8T", gate=0.3,
  why="La campana africana de doce pulsos sobre tresillos de corchea, contra el kick a negras.")
P("bajo", "Bajo largo de afro house", "x.x.", rate="1/4", notes=[0, 0, -2, 0, 0, 0, 2, 0], oct=[-1], gate=1.9,
  why="Dos notas de blanca por compás, con la frase en dos compases: dejan todo el sitio a la percusión.")
P("bajo", "Bajo de doce contra dieciséis", "X...x..x..x...x.", notes=[0, 0, 0, 2, 0, 0, 4, 0, 0, 0, 2, 0], oct=[-1], gate=0.5,
  why="Las notas en un ciclo de 12 sobre un ritmo de 16: el bajo da otra vuelta cada compás.")
P("acordes", "Acordes que respiran", "x..x..x.", rate="1/8", gate=1.2,
  why="Acordes en 3-3-2 a corcheas, largos y suaves, que flotan sobre la percusión.")
P("melodia", "Flauta en tresillos", "x..x.xx..x..", rate="1/8T", notes=[4, 0, 0, 2, 0, 4, 5, 0, 0, 4, 0, 0], gate=0.8,
  why="Una flauta que canta en tresillos de corchea por encima del compás binario.")

genre("Electrónica", "Progresivo y melódico", 124, 0, "melodic", "120–130 BPM")
P("bajo", "Bajo rodante melódico", ".xXx.xXx.xXx.xXx", notes=[0, 0, 0, 0, 0, 0, 0, 0, -2, -2, -2, -2, -3, -3, -1, -1], oct=[-1], gate=0.4,
  why="Semicorcheas que dejan libre el kick, con acento en el contratiempo, y cambian de nota cada medio compás: el bajo del melodic techno.")
P("bajo", "Bajo pulsante", "x.X.x.X.x.X.x.X.", notes=at(16, s12=-2, s14=-1), oct=[-1], gate=0.45,
  why="Corcheas con el contratiempo más fuerte que el tiempo: el bajo que pulsa en el progressive house.")
P("acordes", "Stab de melodic house", "x......x......x.", gate=0.4,
  why="Tres acordes por compás separados de forma irregular, para dejarlos en un eco largo.")
P("melodia", "Arpegio cinematográfico", "xxxxxxxxxxxx", rate="1/16T", notes=[0, 7, 4, 9, 7, 4, 2, 7, 4, 9, 7, 4], gate=0.7,
  why="Un arpegio en tresillo de semicorchea que salta por el acorde: la melodía épica del melodic techno.")
P("melodia", "Lead de melodic techno", "x...x.x.", rate="1/8", notes=[4, 0, 0, 0, 3, 0, 2, 0], gate=1.8,
  why="Tres notas largas que bajan, una melodía que se estira por encima del bajo rodante.")
P("melodia", "Pluck progresivo", "x.xx.x.xx.x.x.x.", notes=[0, 2, 4, 2, 7, 4, 2, 4], gate=0.4,
  why="Un pluck sincopado de semicorcheas con las notas en ciclo de 8, que se desplaza respecto al ritmo.")
P("golpe", "Tom en tresillo", "x..x..x..x.x", rate="1/8T", notes=[0, 0, 4, 0, 2, 0], gate=0.4,
  why="Toms en tresillo de corchea que cruzan el kick a negras y dan movimiento hipnótico.")

genre("Electrónica", "Techno: minimal y hard", 130, 0, "techno", "minimal 124–130 BPM; hard techno 145–160")
P("bajo", "Rumble de hard techno", "..Xx..Xx..Xx..Xx", oct=[-1], gate=0.35, bpm=150,
  why="El retumbe grave que sigue a cada kick en el hard techno, en los dos últimos golpes de cada tiempo.")
P("bajo", "Bajo industrial", "X.x.....X.x.....", notes=at(16, s2=1, s10=-1), oct=[-1], gate=0.4, bpm=145,
  why="Un bajo duro que se mueve medio tono arriba y abajo: la tensión del techno industrial.")
P("golpe", "Clic en ciclo de cinco", "x..x.", gate=0.2, bpm=126,
  why="Un clic en un ciclo de cinco pasos que se desplaza contra el compás: el minimal que no se repite igual.")
P("golpe", "Percusión en ciclo de siete", "X..x.x.", notes=[0, 0, 0, 2, 0, 4, 0], gate=0.2, bpm=126,
  why="Una percusión en un ciclo de siete pasos: cada compás cae en otro sitio.")
P("golpe", "Hat de hard techno", "..x...x...x...4.", gate=0.2, bpm=150,
  why="El hat a contratiempo del hard techno con un redoble de fusas al final del compás.")
P("acordes", "Stab industrial", "x..x..x.........", gate=0.2, bpm=140,
  why="Tres golpes secos de acorde y silencio: el stab del techno de almacén.")
P("melodia", "Secuencia con redobles", "x.x2x.x.x.x4x.x.", notes=[0, 0, 1, 0, 0, 3, 0, 1], gate=0.3, bpm=145,
  why="Una secuencia corta con redobles que tartamudean, como un sinte modular empujado al límite.")

genre("Electrónica", "UK garage y 2-step", 134, 45, "garage", "130–138 BPM, con swing")
P("bajo", "Bajo de 2-step", "x.....x...x...x.", notes=at(16, s6=2, s14=-2), oct=[-1], gate=0.5,
  why="El bajo que sigue al kick roto del 2-step, con swing de semicorcheas.")
P("bajo", "Bajo de órgano", "x..x..x..x.x.x..", notes=at(16, s9=4, s11=4, s13=2), oct=[-1, 0], gate=0.35,
  why="Un bajo de órgano saltarín con octavas, el del garage de finales de los 90.")
P("acordes", "Stabs de órgano", "..x..x.....x..x.", gate=0.25,
  why="Acordes de órgano cortos que caen fuera del tiempo, siempre con swing.")
P("acordes", "Acorde adelantado", "x....x..", rate="1/8", gate=2.0,
  why="Un acorde largo en el 1 y otro que se adelanta al 3: el empujón del 2-step.")
P("melodia", "Corte de voz con swing", "x.x...x.x.x.....", notes=at(16, s2=2, s6=4, s8=2), gate=0.35,
  why="Una frase troceada con swing, como las voces cortadas del garage.")
P("golpe", "Kick de 2-step", "X......x..X.....", gate=0.5,
  why="El bombo del 2-step: el 1 y el golpe que se salta el 3 y cae después.")
P("golpe", "Hats con swing", "..xx..x...x...xx", gate=0.3, swing=50,
  why="Hats a semicorcheas sueltas, con el swing que define el garage.")
P("golpe", "Aro de garage", ".x.....x.....x..", gate=0.3,
  why="Un aro en sitios inesperados que se cruza con la caja.")

genre("Electrónica", "Bassline y speed garage", 138, 0, "bassline", "135–142 BPM")
P("bajo", "Bajo de órgano M1", "x.x..xx.x.x..xx.", notes=[0, 0, 0, 2, 0, 0, 0, 4], oct=octs(16, -1, s3=0, s8=0, s13=0), gate=0.3,
  why="El órgano grave y cortado del bassline de Sheffield, con saltos a la octava.")
P("bajo", "Wobble con saltos", "xxxxxxxxxxxxxxxx", notes=at(16, s8=-2, s12=-1), oct=[-1, 0, -1, -1, 0, -1, -1, 0], gates=[0.3, 0.6, 0.3, 0.9], gate=0.5,
  why="Semicorcheas que saltan de octava con duraciones distintas: el bajo elástico del bassline.")
P("bajo", "Bajo de speed garage", "x...x.x...x.xx..", notes=at(16, s6=-2, s12=2, s13=0), oct=[-1], gate=0.6, swing=20,
  why="El bajo grueso del speed garage, con el kick a negras y un swing ligero.")
P("acordes", "Stab de órgano M1", "x..x.x....x..x..", gate=0.25,
  why="Acordes de órgano en síncopas cortas, el sonido del M1 que volvió con el bassline.")
P("melodia", "Voz cortada de bassline", "x.x.x.2...x.x.4.", notes=[4, 4, 2, 0], gate=0.3,
  why="Una voz cortada a corcheas con redobles que la hacen tartamudear.")
P("golpe", "Hats de speed garage", "...x...x...x...x", gate=0.25,
  why="El hat en la última semicorchea de cada tiempo: el empuje del speed garage.")
P("golpe", "Caja de bassline", "....X......xX...", gate=0.35,
  why="La caja en 2 y 4 con golpes que se adelantan, sobre el kick recto.")

genre("Electrónica", "Breakbeat y electro", 125, 0, "electro", "110–135 BPM")
P("golpe", "Kick de electro", "X.....x...x..x..", gate=0.5,
  why="El kick sincopado del electro y el Miami bass: el 1, el contratiempo del 2 y dos golpes al final.")
P("golpe", "Kick de break", "X.x...x...x.....", gate=0.5, bpm=120,
  why="El bombo de un break de funk troceado: dos golpes pegados al empezar.")
P("golpe", "Caja de break con fantasmas", "....X..g.g.gX...", gate=0.3, bpm=120,
  why="La caja de un break con sus fantasmas, la que se trocea en el breakbeat y el big beat.")
P("bajo", "808 de electro", "X.....x...x.x...", notes=at(16, s10=-2, s12=-1), oct=[-1], gate=1.2,
  why="Un 808 largo que sigue al kick del electro y baja al final del compás.")
P("bajo", "Bajo de nu skool breaks", "x..x.x..x..x.x.x", notes=[0, 0, 3, 0, 1, 0, 0, 4], oct=octs(16, -1, s5=0, s13=0), gate=0.35,
  why="Un bajo nervioso de semicorcheas con medio tono y octavas, el de los breaks de principios de siglo.")
P("acordes", "Stab de electro", "..x...x......x..", gate=0.2,
  why="Acordes de sinte cortísimos que esquivan el kick sincopado.")
P("melodia", "Melodía de robot", "x.x.x.x.x.x.x...", notes=[0, 0, 4, 4, 2, 2, 0], gate=0.3,
  why="Corcheas cortas y mecánicas con las notas en ciclo de 7: la melodía robótica del electro.")

genre("Electrónica", "Drum & bass y jungle", 172, 0, "dnb", "160–178 BPM")
P("golpe", "Kick de two-step", "X.........X.....", gate=0.5,
  why="El kick del two-step del drum and bass: el 1 y el contratiempo del 3.")
P("golpe", "Kick del amen", "X.X.......XX....", gate=0.4,
  why="El bombo del break amen: dos golpes al empezar y dos pegados en el 3.")
P("golpe", "Caja del amen con redobles", "....X..x.x..X..2", gate=0.3,
  why="La caja del amen con su síncopa y un redoble al final, como en el jungle troceado.")
P("golpe", "Shaker de drum and bass", "xXgxxXgxxXgxxXgx", gate=0.2,
  why="Semicorcheas con acento en el contratiempo: el brillo rápido que va por encima.")
P("bajo", "Bajo de rollers", "X..x......x.xx..", notes=at(16, s3=-1, s12=-2, s13=-3), oct=[-1], gate=0.8,
  why="El bajo de los rollers: sigue al two-step y rueda con dos notas al final.")
P("bajo", "Sub de jungle", "x..x", rate="1/4", notes=[0, 0, 0, -2, 0, 0, 0, -3], oct=[-1], gate=2.0,
  why="Un sub de blancas que cae en el 1 y en el 4 y cambia de nota cada compás: medio tiempo bajo la batería rapidísima.")
P("acordes", "Acordes de liquid", "x...x..x", rate="1/8", gate=1.8,
  why="Acordes largos y cálidos con un golpe adelantado: la armonía del liquid funk.")
P("melodia", "Melodía de liquid", "x..x.x..", rate="1/8", notes=at(8, s0=4, s3=2, s5=4), gate=2.0,
  why="Notas largas y luminosas por encima del ritmo rápido, como un piano o una voz en el liquid.")

# ===============================================================================================================
def parse(steps):
    on, vel, rat = [], [], []
    for c in steps:
        on.append(0 if c == "." else 1)
        vel.append({"X": 120, "x": 95, "g": 45}.get(c, 95 if c.isdigit() else 100))
        rat.append(int(c) if c.isdigit() else 1)
    return on, vel, rat

def cpp_list(v, floats=False):
    return "{ " + ", ".join((repr(float(x)) + "f" if floats else str(int(x))) for x in v) + " }"

def u8(s):
    return s.replace("\\", "\\\\").replace('"', '\\"')

def ordered():
    out = []
    for g in GENRES:
        items = [p for p in PRESETS if p["cat"] == g["name"]]
        out += sorted(items, key=lambda p: ROLE_ORDER[p["role"]])
    return out

def why_text(p):
    return p["why"] + f" Tempo orientativo del género: {p['tempo']} (sigue el del proyecto)."

def make_inc(path):
    L = ["// The genre presets of ARP · SEQ (17-12-2026), generated by docs/presets_generos/generos.py: do not edit by hand.",
         "// Research: docs/presets_generos/PROPUESTA.md (BeatShuffler's genre study + production sources). Each genre brings",
         "// bass, chords (in the Arpegiador, Estilo Acorde), melody and a hit (one note, for a percussion sample). In the menu",
         "// they go under Urbano and Electrónica. Added after the 200 first presets, so those keep their place.", ""]
    for p in ordered():
        on, vel, rat = parse(p["steps"])
        code, _ = RATES[p["rate"]]
        b = f'{{ ArpBuilder b ("{u8(p["cat"])}", "{u8(p["name"])}"); b.group ("{p["group"]}")'
        b += f".arp (Chord, {code}, 1)" if p["role"] == "acordes" else f".seq (Forward, {code})"
        b += '.on ("' + "".join("x" if o else "." for o in on) + '")'
        if any(v != 100 for v, o in zip(vel, on) if o):
            b += ".vel (" + cpp_list([v if o else 100 for v, o in zip(vel, on)]) + ")"
        if any(r != 1 for r in rat):
            b += ".rat (" + cpp_list(rat) + ")"
        if p["role"] != "acordes" and any(n != 0 for n in p["notes"]):
            b += ".notes (" + cpp_list(p["notes"]) + ")"
        if p["role"] == "acordes" and any(n != 0 for n in p["notes"]):
            b += ".notes (" + cpp_list(p["notes"]) + ")"
        if any(o != 0 for o in p["oct"]):
            b += ".oct (" + cpp_list(p["oct"]) + ")"
        b += ".gates (" + cpp_list(p["gates"], True) + ")"
        if any(c != 1 for c in p["chance"]):
            b += ".chance (" + cpp_list(p["chance"], True) + ")"
        if p["swing"]:
            b += f".swing ({p['swing']})"
        b += f'\n    .why ("{u8(why_text(p))}"); add (b); }}'
        L.append(b)
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(L) + "\n")
    print(len(PRESETS), "presets ->", path)

# ===============================================================================================================
# Revisión: nombres únicos (también frente a los 200 de antes), longitudes, y ritmos repetidos.
def review(existing_inc):
    text = open(existing_inc, encoding="utf-8").read()
    old_names = set(re.findall(r'ArpBuilder b \([a-zA-Z]+, "([^"]*)"', text))
    old_on = re.findall(r'ArpBuilder b \([a-zA-Z]+, "([^"]*)"\);[^\n]*?\.on \("([^"]*)"\)', text)
    problems = 0
    names = [p["name"] for p in PRESETS]
    for n in set(names):
        if names.count(n) > 1 or n in old_names:
            print("NOMBRE REPETIDO:", n); problems += 1
    for p in PRESETS:
        for lane in ("notes", "oct", "gates", "chance"):
            if len(p[lane]) > 16:
                print("CARRIL DE MÁS DE 16:", p["name"], lane); problems += 1
        if len(p["steps"]) > 16:
            print("PASOS DE MÁS DE 16:", p["name"]); problems += 1
        if not (-7 <= min(p["notes"]) and max(p["notes"]) <= 14 and -2 <= min(p["oct"]) and max(p["oct"]) <= 2):
            print("FUERA DE RANGO:", p["name"]); problems += 1
        if max(p["gates"]) > 2.0 or min(p["gates"]) < 0.05:
            print("GATE FUERA DE RANGO:", p["name"]); problems += 1
    # mismo ritmo (pasos y ritmo) dentro de un papel
    seen = {}
    for p in PRESETS:
        on = "".join("x" if c != "." else "." for c in p["steps"])
        seen.setdefault((on, p["rate"]), []).append(f'{p["cat"]} / {p["name"]} ({p["role"]})')
    for (on, rate), who in seen.items():
        if len(who) > 1:
            print(f"MISMO RITMO {on} {rate}:", " | ".join(who))
    for n, on in old_on:
        for p in PRESETS:
            if "".join("x" if c != "." else "." for c in p["steps"]) == on:
                print(f"RITMO YA EXISTENTE en «{n}»: {p['cat']} / {p['name']}")
    per = {}
    for p in PRESETS:
        per.setdefault(p["cat"], {}).setdefault(p["role"], 0)
        per[p["cat"]][p["role"]] += 1
    for g in GENRES:
        r = per[g["name"]]
        print(f'{g["group"]:12} {g["name"]:28} {sum(r.values())}  ' + ", ".join(f"{k} {v}" for k, v in sorted(r.items(), key=lambda kv: ROLE_ORDER[kv[0]])))
    print(len(PRESETS), "presets,", sum(1 for p in PRESETS if p["role"] == "acordes"), "en el Arpegiador;", problems, "problemas")
    return problems

# ===============================================================================================================
# Escucha (necesita numpy): el patrón como lo toca el secuenciador, en La menor, sobre una batería del género.
def render_all(dest):
    import numpy as np
    SR = 48000
    MINOR = [0, 2, 3, 5, 7, 8, 10]
    def degree(d):
        o, i = divmod(d, 7)
        return 12 * o + MINOR[i]
    def voice(kind, freq, dur, v):
        n = int(dur * SR); t = np.arange(n) / SR
        if kind == "bajo":
            s = np.sin(2 * np.pi * freq * t) + 0.25 * np.sin(4 * np.pi * freq * t); env = np.minimum(1, t / 0.004) * np.exp(-t * 2.5)
        elif kind == "acordes":
            s = sum(np.sign(np.sin(2 * np.pi * freq * k * t)) * 0.3 / k for k in (1, 2)) + np.sin(2 * np.pi * freq * t) * 0.5
            env = np.minimum(1, t / 0.003) * np.exp(-t * 4)
        elif kind == "melodia":
            s = np.sin(2 * np.pi * freq * t + 1.5 * np.sin(2 * np.pi * freq * 2 * t) * np.exp(-t * 8)); env = np.minimum(1, t / 0.002) * np.exp(-t * 3)
        else:
            s = np.sin(2 * np.pi * freq * t * (1 + 2 * np.exp(-t * 60))) * 0.7 + np.random.default_rng(1).uniform(-1, 1, n) * np.exp(-t * 90) * 0.5
            env = np.exp(-t * 18)
        rel = np.minimum(1, (n - np.arange(n)) / (0.004 * SR))
        return s * env * rel * (v / 127) ** 1.5
    def drum(kind, v):
        n = int(0.25 * SR); t = np.arange(n) / SR
        rng = np.random.default_rng({"K": 1, "S": 2, "H": 3, "O": 4}[kind])
        if kind == "K": s = np.sin(2 * np.pi * 50 * t * (1 + 3 * np.exp(-t * 40))) * np.exp(-t * 9)
        elif kind == "S": s = (rng.uniform(-1, 1, n) * 0.6 + 0.4 * np.sin(2 * np.pi * 190 * t)) * np.exp(-t * 22)
        elif kind == "H": s = np.diff(rng.uniform(-1, 1, n + 1)) * 0.3 * np.exp(-t * 70)
        else: s = np.diff(rng.uniform(-1, 1, n + 1)) * 0.3 * np.exp(-t * 12)
        return s * v
    def render(p, bars=4):
        beat = 60 / p["bpm"]; total = int(bars * 4 * beat * SR) + SR; out = np.zeros(total)
        _, sb = RATES[p["rate"]]
        on, vel, rat = parse(p["steps"])
        rng = random.Random(7); sw = p["swing"] / 100 * sb / 3
        for k in range(int(round(bars * 4 / sb))):
            if not on[k % len(on)] or rng.random() > p["chance"][k % len(p["chance"])]:
                continue
            v = vel[k % len(vel)]; reps = rat[k % len(rat)]; sub = sb / reps
            g = p["gates"][k % len(p["gates"])]; d = p["notes"][k % len(p["notes"])]; o = p["oct"][k % len(p["oct"])]
            if p["role"] == "acordes": notes = [57 + degree(d + c) for c in (0, 2, 4, 6)]
            elif p["role"] == "golpe": notes = [45 + degree(d) + 12 * o]
            else: notes = [57 + degree(d) + 12 * o - (12 if p["role"] == "bajo" else 0)]
            for r in range(reps):
                a = int((k * sb + (sw if k & 1 else 0) + r * sub) * beat * SR)
                for n in notes:
                    w = voice(p["role"], 440 * 2 ** ((n - 69) / 12), max(0.03, g * sub * beat), v) * (0.5 if p["role"] == "acordes" else 0.9)
                    out[a:a + len(w)] += w[: total - a]
        b = BEATS[next(g["beat"] for g in GENRES if g["name"] == p["cat"])]
        bsw = b.get("swing", 0) / 100 * 0.25 / 3
        for line in "KSHO":
            pat = b.get(line)
            if not pat: continue
            for k in range(bars * 16):
                c = pat[k % 16]
                if c == ".": continue
                vv = {"X": 0.9, "x": 0.7, "g": 0.35}[c] * (0.35 if p["role"] == "golpe" else 0.55)
                a = int((k * 0.25 + (bsw if k & 1 else 0)) * beat * SR); w = drum(line, vv)
                out[a:a + len(w)] += w[: total - a]
        return out / (max(1e-9, np.abs(out).max()) / 0.8)
    roles = {"bajo": "Bajo", "acordes": "Acordes", "melodia": "Melodía", "golpe": "Golpe"}
    for gi, g in enumerate(GENRES):
        folder = os.path.join(dest, g["group"], f"{gi + 1:02d} {g['name'].replace(':', ' -')}")
        os.makedirs(folder, exist_ok=True)
        for i, p in enumerate([p for p in ordered() if p["cat"] == g["name"]]):
            x = render(p)
            with wave.open(os.path.join(folder, f"{i + 1:02d} {roles[p['role']]} - {p['name']}.wav"), "wb") as f:
                f.setnchannels(1); f.setsampwidth(2); f.setframerate(SR)
                f.writeframes((np.clip(x, -1, 1) * 32767).astype(np.int16).tobytes())
    print(len(PRESETS), "audios en", dest)

if __name__ == "__main__":
    here = os.path.dirname(os.path.abspath(__file__))
    src = os.path.join(here, "..", "..", "Source")
    cmd = sys.argv[1] if len(sys.argv) > 1 else "revisar"
    if cmd == "inc":
        make_inc(os.path.join(src, "PatternPresetsGeneros.inc"))
    elif cmd == "audio":
        render_all(sys.argv[2])
    else:
        sys.exit(1 if review(os.path.join(src, "PatternPresetsArp.inc")) else 0)
