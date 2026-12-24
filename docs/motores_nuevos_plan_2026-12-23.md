# Motores nuevos y optimización: decisiones y plan (23-12-2026)

Encargo del usuario tras el debate del 23-12. Punto de partida: `3213d0e` (1.0 beta con Auto Gain, publicada).

## Decisiones del usuario

| Tema | Decisión |
|---|---|
| Proyectos y presets propios ya guardados con B, C, D o E | Suenan como antes: conservan el motor de entonces. Lo nuevo, solo en sonidos nuevos. |
| 250 presets de fábrica | Pasan a lo nuevo, con el volumen reajustado y revisados (mudos, sucios, clics). |
| Entrega | Por bloques, con A/B a volumen igualado. Se sigue cuando el usuario dice qué se queda. Lo que no cambia el sonido no necesita escucha. |
| Material | Bajos y 808; teclas, plucks y cuerdas; voces y vientos; pads, acordes y texturas. |
| A · Vida | El valor de serie da el sonido de hoy. A la izquierda más quieto, a la derecha más movimiento. |
| D · Mandos | Tono, Golpe y Ruido en dB. Golpe sustituye a «Gan. trans.» en los sonidos nuevos. Los tres a 0 dB: el sample. |
| D · Golpe al transponer | Menú: sigue la nota (de serie) o conserva su tono original. |
| E · Forma del grano | Un mando continuo, de suave a percusivo, modulable. Coherente encendido solo en sonidos nuevos con nota clara. |
| Motor recomendado | Lo sugiere junto a MOTOR, con el motivo y un clic para aplicarlo. Además un interruptor «Auto», apagado de serie, que lo pone solo al cargar un sample nuevo. |
| F · Ruido | Se estira aparte y un mando Ruido decide cuánto suena (0 dB: su nivel propio). |
| C · CPU | Máxima calidad: puede gastar más que hoy si se nota. |
| Análisis de C y D | Puede tardar lo que haga falta (se ve ANALIZANDO). |

## Bloques

1. **Sin cambio de sonido:** limitador y medidor de salida, FFT rápida en el ruido de C, bloques lentos de F en tiempo real. (El motor recomendado pasa al bloque 5: depende de cómo suenen los motores nuevos.)
2. **A y E:** Vida, forma del grano, Coherente automático. **Hecho; el usuario lo escuchó el 23-12: «se queda todo»** (escucha en `release/escucha_motores_bloque2_2026-12-23`).
3. **B y C:** lo que suena después del final del sample (ahí está la suciedad de los graves), plucks transpuestos, seguimiento de los armónicos en todo el sonido. **Hecho y aprobado el 23-12.**
4. **D y F:** separación en tono, golpe y ruido; ruido de F aparte. **Hecho; visto bueno del usuario el 23-12** (escucha en
   `release/escucha_motores_bloque4_v2_2026-12-23`).
5. **Cierre:** motor recomendado con su Auto, presets de fábrica, manuales, ayuda, dado, auditoría completa. Publicar solo cuando el usuario lo pida.

## Medidas de partida (23-12, 48 kHz, cello, 4 notas, bloque de 128, % de un núcleo)

A 1,8 · B 8 · C 11 · D 9 · E 1,9 · F 8,5. Limitador y medidor: del 13 % (C) al 24 % (F) de ese tiempo.
E sin Coherente, tono de 220 Hz a -12: -69 cents y -27 dB. AVX2: sin mejora salvo en A.

**Corrección del ruido (23-12).** La primera medida (bajo de 55 Hz: B y D -29 dB a +5; C -16,5 a +12) mezclaba dos tramos: un sample de
3 s tocado más agudo se acaba antes, y la ventana seguía midiendo. Separados (ruido entre armónicos antes / después del final del sample):

| Sonido | B y D | C |
|---|---|---|
| bajo 55 Hz, +5 | -58,6 / -27,9 | -58,3 / -9,2 |
| bajo 55 Hz, +12 | -60,4 / -29,0 | -59,8 / -9,2 |
| tono 220 Hz, +12 | -90,8 / -62 | -76,5 / -62,1 |
| pulsado 330 Hz, +12 | -49,4 / -59,3 | -63,7 / -8,9 |
| pad ancho, +12 | -90 / -48 | -75,5 / -60 |

Mientras el sample dura, los tres transponen los graves limpios. La suciedad está en la prolongación, sobre todo en C.
Con «Sostenido», el bajo a tono da -18,8 dB en B y D, y -48,4 en C.

## Bloque 3: B y C (23-12)

**Qué cambia (solo en sonidos nuevos; `newEngines` = 0 conserva lo de antes):**

- **B:** el trozo que se repite al sostener o al pasar el final se elige y se cierra a un número entero de ciclos, con el color
  igualado, y los granos arrancan en fase entre sí.
- **C:** los armónicos se siguen por todo el sonido (hasta 128; estéreo, 256 por lado), con la ventana que más tonos separa. Al
  sostener, o al pasar el final, la nota descansa en la media de su alrededor y no en el instante en que se paró. El fundido de un
  corte (los últimos 60 ms) no cuenta como sonido.

**Medidas, sonidos sintéticos (ruido entre armónicos después del final):** bajo 55 Hz a +12, B -29,0 → -47,0 y C -9,2 → -60,3;
pulsado 330 Hz a +12, C -8,9 → -63,7. Sostenido, bajo a tono: B -18,8 → -48,2.

**Medidas, 12 samples cortados mientras suenan, nota de 4,5 s a +5** (diferencia de timbre con el final del sample, dB; menos es mejor):

| Sample | B antes | B ahora | C antes | C ahora |
|---|---|---|---|---|
| 808 | 1,4 | 0,4 | 2,2 | 0,7 |
| Bajo sub | 1,4 | 0,1 | 1,5 | 0,0 |
| Guitarra | 0,3 | 0,2 | 1,6 | 1,0 |
| Flautas | 0,8 | 0,1 | 4,7 | 1,4 |
| Metales | 3,2 | 1,8 | 4,9 | 3,6 |
| Voz cortada | 3,8 | 8,0 | 8,4 | 3,5 |
| Susurro | 1,5 | 2,8 | 8,6 | 2,9 |
| Pad hellstar | 3,1 | 3,1 | 14,8 | 1,6 |

Los números de B de las dos voces son de antes del último cambio: los sonidos irregulares (voces en sílabas, pads que bombean) vuelven
en B al método de antes (`regular` en `buildSource`), y miden igual que antes.

**Fallo de antes, encontrado y arreglado:** al cerrar un proyecto o quitar el plugin con el ordenador muy cargado, el DAW podía quedarse
colgado: `juce::ThreadPool` mata sus hilos a los 500 ms. Ahora los trabajos van en `Source/JobPool.h`, que siempre espera, y el análisis
se rinde al cerrar (60 instancias cerradas mientras analizan: de 43 s a 4 s).

**El usuario lo escuchó el 23-12: «se queda todo»** (escucha en `release/escucha_motores_bloque3_2026-12-23`), incluido que en B el 808 y los
metales sigan apagándose como el sample en vez de mantenerse.

**Cambios de después en B:** los granos leen el centro del bucle (`SustainSource::middle`), porque su principio mezcla los dos extremos y ensuciaba los
acordes mantenidos; Spray esparce el mismo tiempo que antes aunque el bucle sea más largo; los sonidos irregulares conservan el método de antes.
En C, los silencios entre sílabas no cuentan para la media en la que descansa la nota.

## Bloque 4: D y F (23-12)

**Qué cambia (solo en sonidos nuevos):**

- **Separación** (`Source/Parts.h`, en el análisis, samples de hasta 30 s): tono, golpe y ruido, que sumados dan el sample exacto. Cuesta unos
  140 ms por segundo de sample. Error de cada parte sobre mezclas conocidas: de -38 a -66 dB.
- **D:** mandos Tono, Golpe y Ruido (-24 a +12 dB; al mínimo, mudo) y menú «Golpe al transponer». Con los tres a 0 dB es el sample. Cada golpe
  se lee entero y a su velocidad, colocado por su momento más fuerte, aunque el tiempo se estire o el Warp lo cambie. Al sostener se repite
  solo el tono, con el ruido como aire continuo; si en ese tramo hay golpes, siguen sonando.
- **F:** lo que no es nota (golpe y ruido) se genera como ruido nuevo con el color y el nivel del sample, y un mando Ruido decide cuánto suena.

**Medidas:** F a x100, desigualdad del ruido («silbido») de 1,9-6,3 dB a 0,8-3 en la mayoría; quedan más altos los que tienen líneas propias (flauta 3,9,
pad hellstar 3,2, voz cortada 4,6, metales 8,1). Nivel igual (±0,4 dB). D sostenido: claridad del 808 38,1 (el sample, 36,1) y del contrabajo 35,9.

**Las tres dudas de la primera escucha, revisadas («Revisa las dudas y encuentra la manera de mejorarlo», 23-12):**

1. *D sostenido, «voz ah», con más aire que antes.* Los armónicos débiles o borrosos iban al ruido, el nivel del aire se medía con los soplos del ataque
   dentro (hasta 7,7 dB de más en metales) y los granos perdían de 1 a 3 dB de tono. Ahora: segunda pasada por armónicos, nivel del aire por lo que hay casi
   siempre (`shareOfBreath`) y ganancia exacta de los granos (`fullGain`). Tono 68 → 71 % (el sample, 72; B, 72).
2. *F, el pad hellstar, menos nota.* Las líneas fijas entre armónicos iban al ruido: ahora se buscan sobre 0,7 s (`Parts::lines`), midiendo cada momento
   contra lo que suena cerca, y se quedan en el tono. Tono 79 → 90 % (publicado, 87). Las que entran son del sample: la mitad primera y la segunda
   coinciden (0,8-0,96) en flauta, pad y metales; en ruido sería 0.
3. *«Golpe al transponer», ¿se nota?* En 36 samples percutidos cambia el arranque 4-5 dB por banda a ±12 y 8 a +24, y pasa de 3 dB en dos de cada tres. No se nota
   cuando el golpe queda más de 22 dB por debajo del pico: ahí el menú y Golpe salen atenuados (`Parts::struck`).

La nota mantenida pierde agudos por encima de 8 kHz por Apagado (0,5 de serie), no por los motores: para medir el aire, Apagado a 0.

**Tiempo real (acordes sostenidos, publicado → ahora):** F, bloques de 256: 6 notas 9 bloques tarde → 0, 8 notas 26 → 0; gasto medio con 8 notas 9,1 → 4,7 %.
C con 8 notas 13,1 → 6,3 % (7,3 con 128 parciales). D, parecido: 8,6 → 9,4 %; notas rápidas 28,6 → 35,8 %. Sin bloques tarde en ninguno.

**Pruebas:** auditoría 966 comprobaciones, motor 366, tiempo real 1020 (ninguna reserva de memoria), redimensionado: 0 fallos. La de clics solo
llegó a unos 40 presets de fábrica por sample; el banco entero, en el bloque 5.

**B, los graves mantenidos en Granular (pedido por el usuario el 23-12: «Si corrige en B, has lo que tenga que hacer»):** el 808 bajaba 3,6 dB en su
nota y 8,7 una octava abajo. Ahora B mide lo que pierden los granos (`fullGain`, como D): +0,1 y +0,2 dB. Y con menos de tres ciclos por grano (notas por
debajo de unos 38 Hz con el Grano de serie) los armónicos se deformaban hasta 17 dB: el grano mantenido se alarga ahí (`heldGrain`, en B y D), hasta 2,5
veces y nunca si se pide de 30 ms o menos. Escucha: `8_B_nota_mantenida`.

**Fallo de antes, encontrado y arreglado en B y D (sonidos nuevos):** con el Ataque alargado, un sonido que nace de la nada daba un escalón de 6 dB al
cruzar los -60 dB (`modelWhereRead`). Estaba en la versión publicada; los proyectos antiguos lo conservan.

**Proyectos antiguos (`newEngines` = 0) contra lo publicado, 32 casos por motor:** B, D y F idénticos bit a bit; C difiere en su ruido, a -75 dB.

## Bloque 5: cierre (23-12)

**Motor sugerido y Auto (`EngineAdvice.h`):** al cargar un sample, en segundo plano, Reanima toca una nota mantenida con los seis motores (en su nota y una
quinta arriba) y mide cuánto se aparta cada una del sample: color por bandas, claridad, movimiento y arranque. Gana A salvo que otro quede más de 0,6 por
debajo; lo que se apaga solo se queda en A. En 88 samples: 0,7 s de media, 2,9 s el peor; coste medio 3,15 (siempre A 3,68; el mejor posible 3,07).
Interruptor «Auto» (apagado de serie): pone ese motor al cargar un sample nuevo; los loops no se tocan. Un proyecto guardado conserva su motor.
Interruptor «Motores nuevos» en MOTOR (B, C, D, F): vuelve al sonido de antes.

**Presets de fábrica con los motores nuevos** (362, incluido Archivo, con 6 samples; publicado contra ahora, `ReanimaPresetRender <carpeta> comparar <sample>`):
E idéntico bit a bit y A prácticamente igual; en el resto, 67 volúmenes reajustados (de -2,1 a +1,0 dB; mediana de 6 samples). Encontrado y arreglado:

1. *D, chasquido al empezar la nota con Ataque de 1 ms* (Mbira, Requinto de bachata…). Durante el golpe el tono seguía al envolvente con refuerzo: el comienzo flojo de un
   piano entraba a +24 dB. Ahora, mientras suena el golpe, el tono no pasa del nivel que tiene en el sample: los primeros milisegundos son los de antes.
2. *C, pocos Parciales o Ruido bajado en acordes con chorus* (Órgano de formantes, Lead de G-funk): la nota mantenida se quedaba en dos parciales, 8 dB por debajo. El orden
   de los parciales cuenta también lo que suena al final, y los que están entre tono y ruido se mantienen como tono en la medida en que Ruido esté bajado
   (-8,5 → -3,4 dB). Con Ruido en 1 suena igual que lo aprobado. En el banco de 88 samples, C queda igual (4,97).

Queda dicho: con un piano, los presets graves de pocos parciales («Bajo sub», «808 largo») dejan oír más el segundo armónico, que en esos pianos es más fuerte que la fundamental.

**CPU** (48 kHz, buffer de 64, cello, valores de serie; media con 32 notas a la vez, la menor de dos pasadas; publicado → ahora, `research/motores_2026-12-23`):
A 21,4 → 23,1 %, B 28,4 → 26,7, C 46,1 → 40,0, D 27,1 → 38,4, E 13,3 → 14,0, F 22,6 → 28,0-30,6. Con 4 notas, todos entre 2,4 y 5,2 %. D es el que más sube: lee tres
partes en vez de una. En F, con notas de 64 muestras, la mejora del bloque 4 (medida con acordes sostenidos y bloques de 256) no se repite: cuesta algo más que antes.

**Pruebas del bloque 5:** auditoría 977 comprobaciones; las 3 que fallaron eran de tiempos con el equipo cargado y pasan solas (peor bloque 50 y 42 %, copias en 104 ms). Motor 366, sin fallos en dos
pasadas seguidas (una anterior dio un pico en F). Redimensionado sin fallos. Motores de antes contra lo publicado: B, D y F idénticos, C a -75 dB en su ruido.

Tiempo real: 3 samples, sin fallos. Clics y buffers (`ReanimaClickCheck` con `SETTLE`, que ahora espera a que acabe el análisis), los 188 presets de B, C, D y F con un pad: 165 dan lo mismo
bit a bit con buffer de 64 y de 512, y 17 difieren por debajo de -90 dB. Los clics que quedan (22 presets) ya estaban en su mayoría. En los cuatro que más suben (Bocina de estadio, Bramido profundo, Lead hyperpop, Campana crujiente) desaparecen con FX y STEP FX apagados: son de sus efectos, no del motor.

**Defecto de antes, arreglado (a petición):** cuatro presets con CHD (Pluck suspendido, Órgano de gospel, Coro de acordes suspendidos, Pad de acordes en tu tonalidad) cambiaban con el buffer
(de -4,5 a -46 dB): un botón de CHD pulsado o soltado cambiaba el acorde al principio de su bloque, no en su muestra. Ahora cada cambio va en su sitio (`Chd::Changes`) y dan lo mismo bit a bit con 64 y 512.
«Bajo con ARP que respira» no usa CHD: su LFO mueve la duración de las notas y se lee una vez por bloque; el final de cada nota se mueve unos milisegundos (menos de 0,4 dB en la cola). Se queda así.

## Notas equivocadas con un clip en bucle (aviso del usuario, 23-12-2026)

En Live, un clip MIDI tocaba a veces notas que no eran suyas y al parar y arrancar sonaba bien. Reproducido con `ReanimaClickCheck clip <wav> nombre:id=valor,…` (un host que toca un clip de dos
compases en bucle). Causas, todas en la versión publicada:

- **ARP · SEQ:** un paso en la misma muestra que un cambio de acorde sonaba una muestra antes, con el acorde anterior; y al dar la vuelta el bucle dentro de un bloque sonaba dos veces.
- **ARP:** el contador del arpegio seguía de un acorde al siguiente si no había hueco entre ellos: cada vuelta, otras notas. Ahora cada acorde nuevo empieza por su primera nota.
- **CHD, Conducción suave:** al arrancar, la inversión del primer acorde salía del último oído antes de parar. Ahora empieza de nuevo con el transporte.
- **La misma nota en dos acordes seguidos (sin ARP ni CHD):** si el final de la vieja llegaba con el principio de la nueva o unas muestras después, apagaba las dos y al acorde le faltaban las
  notas comunes (68 de 100 acordes con una muestra de retraso, `ReanimaClickCheck chords`). `tidyNotes`: ese final, hasta 5 ms, es de la vieja y va delante. Con ARP · SEQ o CHD, también los finales de
  las demás notas (1 ms). No está comprobado en Live en qué orden manda las notas pegadas.
- **Válvula, limitador, dado o preset con el clip en marcha (sin ARP ni CHD):** cambian el retardo y Live reinicia el plugin; desde el 17-12 lo que suena se conserva, pero el final de una nota que cayera
  en ese instante se perdía y la nota seguía sobre los acordes siguientes (53 57 60 64 en vez de 53 60). Ahora lo conservado acaba con la nota siguiente o al parar el DAW; una tecla mantenida a mano sigue.

El usuario confirmó que le pasaba con ARP y CHD apagados, en un clip de acordes: las dos últimas son las que encajan. Falta que lo pruebe en Live.

Prueba permanente: `auditClipLoop` (nueve modos: sólo notas del clip, cada vuelta igual, lo mismo tras parar, da igual el orden o dos muestras de retraso; y el reinicio con el clip en marcha) y, en ReanimaTests, CHD con botones igual con buffers de 32 a 512.
