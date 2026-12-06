# Explorador: nota, acorde y tonalidad (01-12-2026)

Sin instalar ni guardar en git. Datos, scripts y tablas: `research/tonalidad_2026-12-01/`.
Escucha: `release/escucha_tonalidad_2026-12-01/` (LEEME.txt y lista.csv).

## A. Por qué solo 72 de 7369

### El sistema anterior (`KeyDetect::fromAudio`)

**Cómo analizaba:**
- **Espectro:** cromagrama de los picos del espectro (FFT de 8192, 55 Hz a 2 kHz) sobre la mezcla mono de los primeros 30 s.
- **Armónicos:** un pico a 3 o 5 veces otro más fuerte contaba menos. No separaba la percusión ni el ruido.
- **Notas:** no detectaba notas, fundamentales ni polifonía. Una nota suelta, un acorde y una frase recibían el mismo trato: una
  tonalidad.
- **Tonalidad:** correlación con los perfiles de Krumhansl-Kessler (24 tonalidades).
- **Confianza:** ajuste × margen sobre la segunda mejor × «cuánto del sonido es tonal».
- **Aceptación:** pasaba a fiabilidad con una tabla medida en 1129 samples de Splice (techo de 0,75) y se aceptaba si llegaba
  a 0,6.

**Qué pasaba con los 7369 archivos:**

| Grupo | Archivos |
|---|---|
| No se pueden leer (78 `._` de macOS y 1 dañado) | 79 |
| Con la tonalidad en el nombre (el análisis ni se consulta) | 3451 |
| Con tonalidad aceptada por el análisis | 72 |
| Sin tonalidad | 3767 |

Motivos de rechazo de esos 3767:

| Motivo | Archivos |
|---|---|
| Confianza < 20 % | 3112 |
| Fiabilidad 0,47 | 194 |
| Fiabilidad 0,58 | 71 |
| Sin estimación (corto o silencio) | 390 |

### ¿Rechazados con razón?

Repartidos según el análisis nuevo, los 3767 sin tonalidad son:

| Qué son | Archivos | Comentario |
|---|---|---|
| Golpes o ruido | 2330 (62 %) | no tienen tonalidad |
| Ambiguos | 1097 (29 %) | una a tres notas que encajan en varias tonalidades; 570 con nota predominante clara |
| Una nota sola o un acorde | 230 | no deben llevar tonalidad: ahora reciben su nota o su acorde |
| Tonalidad determinable | 72 | 9 de nivel alto, 39 de nivel medio y 24 de nivel bajo |
| Sin información suficiente | 38 | |

**Conclusión:** la cifra baja no se debía a un sistema demasiado prudente. Casi todo lo que no trae la tonalidad en el nombre es
percusión, FX o fragmentos sin tonalidad definida.

El sistema anterior era, en cambio, poco preciso cuando sí aceptaba. Con la misma regla, en los archivos que dicen su tonalidad en
el nombre, acertaba:
- la tonalidad exacta en el **55 %** de los casos;
- las mismas notas en el **72 %**.

## B. Qué se ha probado (y qué se ha descartado)

Fuentes:
- Faraldo et al. (2016, 2017): perfiles EDMA, sacados de un corpus de música electrónica, en Essentia.
- libKeyFinder (Sha'ath).
- Mauch y Dixon (2010): NNLS Chroma.
- Fitzgerald (2010): separación armónica/percusiva.
- Klapuri (2006): suma de armónicos.

| Técnica | Resultado | Decisión |
|---|---|---|
| Separación armónica/percusiva (medianas) | los golpes ya no llenan el cromagrama; da la medida de «percusivo» | **adoptada** |
| Notas por suma de armónicos con cancelación iterativa | la quinta y la octava de un parcial no cuentan como notas; distingue nota, acorde y frase | **adoptada** |
| Afinación global (desviación de 440 Hz) | corrige muestras desafinadas | **adoptada** |
| Perfiles Temperley + Krumhansl + EDMA, promediados | igual que uno solo con todo el material (38 % exacta) | **adoptada** (sin ganancia sola) |
| Más peso al bajo o raíz cuadrada del perfil | sin mejora (37-38 %) | descartada |
| Armadura primero (qué escala cubren las notas) y luego la tónica | las notas aciertan: el 97 % del peso cae en la escala del nombre | **adoptada** |
| Mayor o relativa menor por el acorde con el que empieza | 92 % del modo en progresiones conocidas, sin sesgo | **adoptada** |
| Dos analizadores, el nuevo y `KeyDetect`, deben coincidir en la armadura | sube el nivel alto del 70 % al 81 % de precisión exacta | **adoptada** |
| Modelo logístico con todas las medidas | 55-75 % de precisión: no mejora la regla y es menos legible | descartado |
| NNLS Chroma completo | coste alto; la suma de armónicos ya resuelve las notas | no implementado |
| Suponer menor (79 % de los nombres de esta biblioteca lo son) | sube la cifra en esta biblioteca, pero es un sesgo | descartado |

## C. Qué se dice de cada archivo

Cada archivo recibe una de estas clasificaciones:
- **Nota:** el sonido toca una nota. Exige:
  - un periodo estable (YIN);
  - la misma nota al frente de las notas encontradas;
  - casi todo el peso en esa nota y su quinta;
  - que las notas no se muevan.
- **Acorde:** tres o más notas a la vez que se mantienen («Lam7», 11 tipos).
- **Tonalidad:** material con al menos 4 notas de una armadura clara.
- **Ambigua:** varias notas que encajan en varias tonalidades, o pocas notas. Si una nota pesa el 40 % o más, se muestra como
  **nota predominante**, que no es una tonalidad.
- **No tonal:** golpes o ruido.
- **Sin información suficiente:** casi no suena.

Una nota suelta nunca recibe tonalidad. «Bass_C» pasa a tener la nota Do y ninguna tonalidad; 321 nombres así dejaban de ser
«Do mayor».

## D. Niveles y cómo se ven

| Dato | Nivel alto (seguro) | Nivel medio (estimación, con «?») |
|---|---|---|
| Tonalidad | 81 % exacta, 92 % mismas notas | 61 % exacta, 78 % mismas notas |
| Nota | 93 % frente al nombre en la biblioteca; 99 % en 1805 notas de referencia | 90 % |
| Acorde | 88 % exacto, 93 % raíz (en 168 acordes de piano real) | 93 % exacto |
| Nota predominante | — | 95 % dentro de la escala del nombre (46 % es la tónica) |

El nivel bajo no se muestra como tonalidad.

**Cómo se ve en el explorador:**
- Lo seguro (metadatos, nombre y análisis de nivel alto) se ve normal.
- Las estimaciones llevan «?» y otro color, por ejemplo «Lam?», «Do3?» o «(Fa#)?».
- **Filtro nuevo «Fiabilidad»:**
  - «Solo datos seguros» (por defecto): una búsqueda por tonalidad no se contamina.
  - «Seguros y estimaciones».
  - «Solo estimaciones»: para revisarlas aparte.
- El filtro de tónica, sin modo, también encuentra las notas sueltas de ese nombre.
- **En la ficha:**
  - una línea nueva, «Contenido»: qué oye el análisis y por qué duda;
  - en cada dato, su origen y su nivel con la precisión medida.

## E. Antes y después, sobre los 7290 archivos legibles

| Métrica | Sistema actual | Sistema mejorado |
|---|---|---|
| Archivos analizados | 7290 | 7290 |
| Tonalidad mostrada (nombre + análisis seguro) | 3451 + 72 | 3130 + 10 |
| Estimaciones de tonalidad (medias, aparte) | — | 48 |
| Notas mostradas | 856 del nombre + 2480 del análisis (62 % de acierto) | 1512 del nombre + 579 del análisis (93 %) |
| Acordes identificados por el análisis | — (solo «acorde» sin nombre) | 109 altos + 362 medios |
| Nota predominante (estimación) | — | 587 |
| Ambiguos | sin clasificar | 2818 |
| No tonales | sin clasificar | 2590 |
| Sin información suficiente | 390 sin estimación | 52 |
| Tonalidades del análisis que contradicen la escala del nombre | 28,5 % de las aceptadas | 7,6 % del nivel alto (22 % del medio, que se marca como estimación) |
| Tiempo de análisis por archivo | 216 ms | 356 ms (+141 ms del análisis nuevo; mediana +117 ms) |

**Errores confirmados:** son los 27 casos de nivel alto en los que el análisis no coincide con el nombre. Revisados
técnicamente:
- 16 son la relativa (las mismas notas);
- 8 tienen notas fuera de la escala del nombre (o el nombre no es exacto o la música está en otro modo);
- 3 son errores claros de tónica.

**Falta la escucha:** la carpeta `1_tonalidad_alta_discrepa_del_nombre` es para eso.

**Sobre los nombres como referencia:** son una referencia imperfecta. Dicen la tonalidad del pack, no siempre la del fragmento,
y simplifican los modos (dórico, menor armónica).

## F. Rendimiento y persistencia

- Lee los primeros 20 s de cada archivo. Memoria por archivo: unos 3 MB mientras se analiza.
- Coste:
  - Con 12 hilos, KeyLab pasa la biblioteca entera en unos 5 min.
  - El catálogo usa un solo hilo de prioridad baja, solo con el explorador abierto, y nunca toca el hilo de audio.
  - Su pasada completa pasa de unos 18 a unos 30 min, la primera vez.
- Caché en formato 2:
  - lee la versión 1;
  - conserva sus datos (se puede buscar al instante);
  - vuelve a analizar solo el audio, en segundo plano;
  - los archivos sin cambios no se vuelven a analizar después.
- Archivos movidos: conservan también el análisis nuevo.
- Pruebas:
  - **ReanimaTests:** todo correcto.
  - **ReanimaAudit:** 9 comprobaciones nuevas (nota, acorde, progresión, loop de batería, casi silencio, «Bass_C», loop sin
    nombre, filtro de fiabilidad).
  - **RtCheck y Snapshot:** ver más abajo.

## Corrección aparte: el hilo del motor F (cambios del 30-11, sin instalar)

La auditoría completa destapó que dos renders del motor F no eran idénticos: diferían a -11,7 dB en una frase con dos notas
ligadas.

**Causa:** el hilo de fondo preparaba cada fotograma con los ajustes del último bloque que había visto, y el hilo de audio con
los del bloque actual. Con la afinación o el color en movimiento, el resultado dependía de cuál llegara antes.

**Arreglo:** cada fotograma toma sus ajustes en el momento en que el hilo de audio lo programa, y los usa en todas sus etapas.

**Comprobado:**
- dos renders iguales a -239 dB, como los demás motores;
- hilo encendido y apagado idénticos byte a byte, con pitch envelope y seguimiento de color.

**Efecto en el sonido:** frente al 2.2.0 solo cambia cuándo se leen esos ajustes. Ahora se toman al empezar cada fotograma, en vez
de en mitad de su preparación. Es una diferencia de milisegundos, solo con la afinación en movimiento.

## Pendiente

- Escuchar `release/escucha_tonalidad_2026-12-01`, sobre todo el grupo 1.
- Reconstruir los PDF del manual: el texto de `guia_completa.html` ya está.
- Probarlo en Live con la biblioteca real: la caché se rehará en segundo plano la primera vez.
