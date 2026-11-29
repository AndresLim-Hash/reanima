# Auditoría técnica de 18 apartados (29-11-2026)

Rama `beta-master-valvula`, sobre el commit `03d3649`. **Sin commit.** Instalado para probarlo en Live (sha
`3fe30b52`), con copia de la versión anterior en `backups\instalado_antes_auditoria18_2026-11-29`.

Todo lo que suena se ha medido con herramientas propias y se ha grabado en
`research/auditoria18_2026-11-29/`, para que lo escuches.

> **Pruebas dentro de Ableton Live 12.4.5** (en una segunda ronda, con permiso; ASIO Audient, 48 kHz, buffer de 64).
> Antes de probar instalé esta versión (sha `3fe30b52`) y guardé copia de la anterior en
> `backups\instalado_antes_auditoria18_2026-11-29` (sha `d6717172`).
>
> - **Bloqueo (punto 5), verificado en Live:** el icono de carpeta se abrió y se cerró 11 veces seguidas, y Live
>   respondió siempre. Además pasé por las fuentes WAVS, PROYECTOS, Splice y Recientes, escuché filas, y «Cargar el
>   último de Splice» cargó `AU_VM12_115_Vocal_Loop_02_Chops_Dry_Cm.wav`.
> - **Arrastre desde el navegador normal de Live, verificado:** al soltar `AF2_Pluck_Blow_Bottle_F.wav` sobre la forma
>   de onda, se carga.
> - **Arrastre desde la pestaña Splice de Live, no funciona:**
>   - Lo intenté dos veces sobre Reanima y no llegó nada, ni siquiera aparece la imagen de arrastre.
>   - El mismo gesto sobre una pista de Live sí funciona: Live crea el clip y descarga el archivo en
>     `User Library\Samples\Splice`.
>   - Conclusión: Live no entrega a un plugin los elementos de su pestaña Splice. Esa carpeta es la que el explorador de
>     Reanima ya lee, así que «Recientes» y «Cargar el último de Splice» dan acceso en un clic.
> - **CPU del motor F, medida por el usuario en Live:** con muchas notas a la vez, X1000 y Seguir al máximo, en
>   distintas posiciones, no se oyen clics ni pops, y la CPU llega como mucho al 50 %. El usuario lo da por bueno.
> - **Warp, escucha A/B del usuario:** Re-Pitch, Tonos y Textura le parecen bien con la versión nueva (motores B–F).
> - **CPU del motor F, prueba que no pude hacer yo dentro de Live.** No pude cambiar el motor: los menús desplegables de Reanima no se
>   abren bajo mi control dentro de Live, aunque los botones y knobs sí responden.
> - **Buffers de 128 y 256 en Live, no medidos.** Con ASIO, el tamaño de buffer solo se cambia en el panel del driver
>   de Audient, una aplicación aparte que no tengo permitida. Las mediciones de CPU de este informe son de
>   `ReanimaCpuBench`.

Leyenda del estado de cada punto:

- **Hecho:** implementado y verificado con pruebas.
- **Parcial:** implementado, pero falta una parte o una decisión tuya.
- **Pendiente:** falta tu escucha o tu decisión.
- **No verificado en Ableton:** la prueba en el host no se pudo hacer.

---

## 5. Bloqueo de Ableton al abrir el explorador desde el icono de carpeta — **Hecho** (verificado en Live)

**Causa (verificada).** `SampleBrowser::SourceModel::paintListBoxItem` leía `sources[row]` sin comprobar el rango.

- **Por qué pasaba:** JUCE también pinta las filas vacías que quedan por debajo de la última fila de una lista, y para
  esas filas llama a la función con un índice mayor que el número de filas.
- **Qué ocurría:** se leía un nombre de fuente fuera de la lista, es decir, memoria cualquiera, y
  `containsIgnoreCase` recorría esa basura.
- **Resultado:** en Release el editor se quedaba colgado en ese recorrido. En una compilación con símbolos fallaba con
  una violación de acceso, y la pila apuntaba exactamente a esa línea (`SampleBrowser.cpp`, `containsIgnoreCase`).
- **Por qué casi siempre:** basta con que la columna de fuentes sea más alta que sus filas, que es lo normal.

**Reproducción.** Nuevo modo `ReanimaSnapshot <carpeta> explorador`:

- abre el editor en una ventana real del escritorio;
- pulsa el icono de carpeta 30 veces, con audio sonando en otro hilo;
- recorre las fuentes y escucha filas.

Antes del arreglo se colgaba en la ronda 0 (en 3 de 4 ejecuciones) o en la 13.

**Arreglo.** Se comprueba el rango en `paintListBoxItem` y en `listBoxItemClicked` de la lista de fuentes. La lista
de archivos ya lo comprobaba, y no hay más listas en el plugin.

**Después del arreglo**, con las versiones Release y con símbolos:

| Prueba | Resultado |
|---|---|
| 30 aperturas y cierres | sin cuelgues |
| Peor parada del hilo de interfaz | 12–22 ms |
| Escucha previa de archivos de 40–60 MB | 7–16 ms |
| Carga de esos archivos mientras suenan notas | el hilo de interfaz se para 49 ms como mucho |

**Otros cambios del punto 5:**

- El diálogo de «Cargar» guardaba un puntero al editor. Ahora guarda el del procesador, que vive más que el editor.
- Nueva prueba fija en `ReanimaSnapshot`: pinta veinte veces un explorador muy alto.

## 3. Cargar desde el navegador de Ableton y desde Splice — **Hecho** (verificado en Live; Splice tiene un límite de Live)

**Lo que dice el código.** El editor acepta archivos arrastrados y también texto con una ruta o `file://`
(`isInterestedInFileDrag`, `textDropped`).

**Lo comprobado en Live** (ver la nota del principio):

- Desde el navegador normal de Live, el arrastre sí carga el sample.
- Desde la pestaña Splice no llega nada al plugin; es un límite de Live.
- Arrastrado a una pista de Live, el sample se descarga en `User Library\Samples\Splice`, y el explorador de Reanima lo
  muestra como fuente «Splice (descargas de Live)».

**Alternativa implementada:**

- El explorador se abre en **«Recientes de Splice»** cuando hay carpetas de Splice.
- Botón nuevo **«Cargar el último de Splice»**: carga lo más reciente de tus carpetas de Splice. Busca en un hilo
  aparte, sin bloquear.
- En este equipo, Live tiene `Documents\Splice` en Places, y el explorador lo encuentra.

**Pendiente:** probar en Live el arrastre desde el navegador normal y desde la pestaña Splice.

## 10 y 11. Motor F: SEGUIR y CPU con X1000 — **Hecho** (salvo el arranque de 8 notas a 256)

**Medición de base.** `ReanimaCpuBench` con `CPUBENCH_CHORDS=1`, un sample de cello, Estirar ×1000, a 44,1 kHz. Los
porcentajes son del tiempo real de cada bloque.

**Causa de los picos de SEGUIR (verificada).** En cada trama FFT, `Stream::shape` calculaba un logaritmo y una
exponencial por bin, hasta 32 768 bins por canal y por voz, todo en una sola etapa de un solo bloque.

- **Arreglo:** la posición de cada bin en la curva se calcula una sola vez por tamaño de trama. La ganancia sale de una
  tabla fina (64 puntos por tramo, 961 exponenciales por trama).
- **Sonido:** se compara volcando la salida (`CPUBENCH_DUMP`). Diferencia máxima 6,8·10⁻⁵, diferencia RMS −104,7 dB
  frente a una señal de −31,7 dB. Es inaudible.
- **A/B:** `SEGUIR_TABLA=0` vuelve al cálculo anterior.

| Buffer 64, SEGUIR 100 % | media antes → ahora | peor bloque antes → ahora | bloques tarde antes → ahora |
|---|---|---|---|
| 1 nota | 3,4 → 2,3 % | 62 → 20 % | 0 → 0 |
| 4 notas | 10,5 → 5,4 % | 103 → 18 % | 21 → 0 |
| 6 notas | 14,8 → 7,5 % | 147 → 22 % | 197 → 0 |
| 8 notas | 19,3 → 9,5 % | 197 → 29 % | 276 → 0 |
| notas rápidas repetidas | 71 → 34 % | 223 → 63 % | 3604 → 0 |

**X1000.** Cuesta lo mismo que ×8, con buffers de 64, 128 y 256 y con 1 a 8 notas (`cpu_F_x1000.txt`). El coste
depende del número de voces y del tamaño de trama, no del estiramiento.

**Picos con buffers grandes.** Antes, cada bloque hacía al menos una etapa por cada 64 muestras. A 256 eso eran
4 etapas por nota adelantadas a la vez.

- **Arreglo:** ahora solo se hacen las etapas que las notas necesitan, repartidas.
- **A/B:** `DRONE_EVEN=0` vuelve al reparto anterior.
- **Resultado:** con 8 notas, SEGUIR y buffer 256 hay 0 bloques tarde (antes 15), y el peor bloque baja de 123 % a 98 %.

**Pendiente.** Ese 98 % ocurre en el arranque del acorde (0,2–0,4 s), cuando las 8 voces preparan su primer
fotograma a la vez. Repartirlo exigiría escalonar el arranque de las voces unos milisegundos, lo que cambia el sonido
del ataque, así que te lo consulto.

**No medido.** El 30 % que ves en Ableton no lo he podido medir en Live. Su medidor no es comparable con este banco.

## 6. Warp Tonos: el soplido — **Hecho** en los motores B–F; **pendiente tu escucha**, y en el motor A sin tocar

**Medición.** HNR, la energía sobre los armónicos de la nota frente a la que hay entre ellos (`soplido.py`).

- Material: piano, cello, flauta, voz, pluck, órgano, guitarra y bajo, a −12, −7, +7 y +12 semitonos, con el motor B.
- Al subir de tono, Tonos tenía mucho más ruido entre armónicos que Textura (cello +12: 24,7 frente a 41,4 dB).
- Al bajar, Tonos y Textura medían lo mismo.

**Causas encontradas y corregidas** (`WarpReader`, solo con `Source::fractional`, que el motor A no usa):

1. **Arranque redondeado de cada grano.** Cada grano empezaba en la muestra entera siguiente a su momento ideal. En
   Tonos se pone un grano por periodo, así que el periodo temblaba hasta una muestra, y ese temblor de fase es ruido en
   los agudos. Ahora el grano empieza en su posición fraccionaria: su lectura y su ventana se desplazan esa fracción.
2. **Cambio brusco de ciclo.** Al subir de tono, un mismo ciclo del sample se repetía varias veces y luego entraba el
   siguiente de golpe. Ahora cada grano mezcla los dos ciclos vecinos según dónde cae el tiempo.

HNR de Tonos con el motor B, más alto es más limpio. Textura queda igual que antes.

| Sample | +12 antes → ahora | +7 antes → ahora |
|---|---|---|
| Cello C4 | 24,7 → 33,8 | 27,7 → 36,1 |
| Flauta A4 | 25,9 → 29,2 | 22,7 → 25,5 |
| Piano C4 | 25,8 → 26,2 | 24,4 → 26,3 |
| Voz «ahh» | 19,5 → 21,6 | 16,5 → 18,8 |
| Órgano | 8,3 → 13,7 | 8,2 → 12,3 |
| Pluck | 14,0 → 14,6 | 9,8 → 10,4 |

**Qué queda:**

- Tonos sigue por debajo de Textura al subir con voz y órgano.
- En el motor A, Tonos queda como estaba hasta que apruebes el A/B.
- No he podido grabar la referencia de Ableton, porque no tengo acceso al host.

**Grabaciones:** `warp_antes/` y `warp_mezcla/` (la versión final), con el motor B.

## 1. Pedales — **Hecho** (no verificado en Ableton)

**Sustain (CC64).**

- **Ya era correcto:** la nota retenida se suelta al levantar el pedal y no se queda colgada.
- **Nuevo:** si repites la misma tecla con el pedal pisado, la nota anterior se funde en 40 ms, en vez de acumularse.
  Con 12 repeticiones hay 2 voces como mucho, sin clic.

**Sostenuto (CC66), nuevo.** Retiene las notas que están pulsadas al pisarlo, no las que se tocan después, y las suelta
al levantarlo. Convive con el sustain.

**Expresión.**

- **Qué hace ahora:** controla el volumen (al cuadrado, como un fader) y el brillo (un paso bajo de 400 Hz a más de
  20 kHz que se abre al subir). Se sigue muestra a muestra en unos 8 ms.
- **Dónde actúa:** sobre las voces, **antes** de los FX, así que las colas siguen. Antes actuaba después de los FX.
- **Al máximo o sin pedal:** el sonido es bit a bit el de antes.
- **Medido con el pedal a 32:** −24 dB y más oscuro.
- **Moverla durante la nota:** sin saltos.

**Selector «CC de expresión»** (CC11, 4, 7, 1, 2), guardado con el proyecto.

**Nueva fuente «Expresión» en la MATRIZ.**

## 2. Remodelar / Sintetizador — **Hecho** el cambio de modo; **pendiente tu escucha** para decidir

**Causa del cambio de mandos.** `handleAsyncUpdate` aplicaba una ADSR de sinte, o la detectada, cada vez que cambiabas
de modo. Ya no lo hace:

- Prueba: 10 cambios seguidos y ningún otro parámetro cambia de valor.
- «Detectado» sigue disponible.
- Se eliminó `applySynthEnvelope`, que había quedado sin uso.

**Qué hace cada modo (código):**

- **Sintetizador:** Aplanar al 100 % y la nota sostenida mientras pulsas. En el motor A activa además su camino propio.
- **Remodelar:** usa Aplanar y Sustain tal como están.

**Ahora que los mandos no saltan, sí difieren de forma medible** (6 samples × motores A–D):

- envolvente: 0,4–22 dB;
- espectro: 1–16 dB;
- nivel de Sintetizador frente a Remodelar: entre +1,1 y −4,7 dB; casi siempre más bajo.

**Grabaciones:** `envmode/s<n>_<motor>_remodelar|sinte.wav`.

## 9. Selector de modo en los motores E y F — **Hecho**

En E y F el selector no actúa en el DSP. Lo que se oía en E era el salto de mandos del punto 2. Ahora se oculta en E y F
y aparece atenuado en LOOP.

## 7. Motor D: la tabla de los knobs — **Medido; cambios pendientes de tu aprobación**

**Método.** `ReanimaBatch perillas` con 29 samples variados. Cada knob se pone en su mínimo y en su máximo, con una nota
de 3 s, y se mide frente a los valores por defecto. El cambio se da en dB: el mayor de nivel, espectro temprano,
espectro tardío y envolvente.

**Causa principal (verificada).** Con **Sustain Natural**, el valor por defecto, la nota del motor D **no entra nunca
en la parte híbrida** (la fuente de sostenido). Por eso casi la mitad de los knobs no tienen nada sobre lo que actuar.

| Knob | Natural (mediana) | Sostenido (mediana) | Diagnóstico | Propuesta |
|---|---|---|---|---|
| Respiración | 0 | 0,2 dB | Rango demasiado sutil (±15 % de nivel, 0,25 % de tono) | Ampliar unas 4 veces |
| Variación | 0,4 | 0,4 dB | Muy sutil | Ampliar |
| Inicio | 32,6 (al máx.) | 7,9 | Funciona | — |
| Transitorio (ms) | 0 | 0,06 dB | Muerto en D: mezcla dos lecturas del mismo audio | Rediseñarlo (cuánto ataque original se conserva) u ocultarlo en D |
| Gan. trans. | 7 | 5,3 dB | Funciona | — |
| Textura | 2,8 | 3,0 dB | Funciona | — |
| Grano | 0,7 | 7,0 dB | Solo actúa en Sostenido | Atenuarlo en Natural |
| Spray | 0,1 | 3,2 dB | Solo actúa en Sostenido | Atenuarlo en Natural |
| Deriva | 0,3 | 2,5 dB | Solo actúa en Sostenido | Atenuarlo en Natural |
| Aplanar | 3,9 | 1,5 dB | Funciona | — |
| Fundido gran. | 0,9 | 2,3 dB | Solo actúa en Sostenido | Atenuarlo en Natural |
| Mezcla gran. | 1,0 | 11,5 dB | Solo actúa en Sostenido | Atenuarlo en Natural |
| Movimiento | 0 | 1,4 dB | Solo actúa en Sostenido; sutil | Atenuarlo en Natural |
| Stretch | 0 | 0 | Solo actúa si la ADSR difiere de la detectada | Explicarlo en el tooltip |
| Modo sustain | 0,2 | 3–3,5 dB | Solo actúa en Sostenido | Ver el punto 8 |

**Datos:** `perillas_D_antes.csv` (Natural) y `perillas_D_sostenido.csv`.

## 8. Motor D: Granular frente a Freeze — **Medido; decisión pendiente**

**En Natural son idénticos:** diferencia espectral de 0,00 dB en 6 de 8 samples. La nota no usa la fuente de sostenido,
así que el selector no hace nada.

**En Sostenido sí son distintos:**

- diferencia espectral entre 2,6 y 33 dB;
- Granular se mueve más que Freeze (1,9–3,5 dB frente a 1,5–2,4 dB).

**Grabaciones:** `granfreeze/`. Los archivos `s` son en Natural y los `h` en Sostenido.

**Propuesta:**

- atenuar el selector en Natural, porque es honesto;
- dar a Granular más evolución por defecto en Sostenido;
- o bien hacer que Natural ceda a la fuente de sostenido cuando el sample se apaga. Esto cambia el diseño de D.

## 4. Válvula: carácter Intenso e iluminación — **Hecho**; **pendiente tu escucha**

**Nuevo parámetro «Circuito»** (Suave / Intenso) con los mismos Amount y Character.

- **Suave:** recorre exactamente el código de antes.
- **Intenso** tiene cuatro partes:
  - **Dos etapas:** un triodo con más drive (3,2 de máximo frente a 1,0) y más asimétrico, seguido de un recorte suave
    tipo pentodo.
  - **«Sag»:** el drive baja en lo que se sostiene, lo que da cuerpo y densidad.
  - **Protección de transitorios:** un seguidor rápido frente a uno lento; en el ataque el drive retrocede.
  - **Nivel:** se iguala a la entrada en unos 300 ms.
- **Cambio de circuito:** fundido de 30 ms, sin clic.

**Medido, con Amount 60 %:**

- Añade +19 dB más que Suave.
- El nivel queda a ±0,3 dB de Suave con un pulsado, un tono y un acorde.
- Conserva la cresta del ataque: 22,9 dB frente a 22,4 dB del original seco. Sin la protección, perdía 4,3 dB.

**Filamento:**

- El **núcleo** muestra Amount: apagado → tibio → ámbar → naranja con centro blanco al 100 %.
- El **halo** muestra la actividad real, es decir, los armónicos añadidos.
- En silencio, al 100 %, hay núcleo al rojo y ningún halo.

## 12. MATRIZ: arrastrar fuentes — **Hecho** (falta probarlo a mano en Ableton)

**Dónde se arrastra.** Hay chips en los títulos de LFO 1–3, ENV 2 y MACROS (1–4), y dos filas con las 16 fuentes en la
página MATRIZ.

**Mientras arrastras:**

- Los mandos que la matriz puede mover se marcan en verde, y el que está bajo el cursor, más.
- Mantener la fuente sobre una pestaña 0,35 s la abre.

**Al soltar.** Se escribe en los parámetros reales de la matriz, así que se guarda, se automatiza y llega al DSP:

- Si la conexión ya existía, se ilumina su fila.
- Si hay sitio, se crea al +25 % en la primera fila libre y se ilumina.
- Si las 8 filas están ocupadas, aparece el aviso «Matriz llena».

**Clic derecho en un mando:** muestra sus conexiones, con la cantidad y «Quitar», y permite «Conectar una fuente».
**Clic derecho en una fila:** muestra su cantidad y «Quitar».

## 13. Indicador de pico del vúmetro — **Hecho**

- **SALIDA (L/R) y MASTER:** el piloto se enciende con el pico y se apaga solo 10 s después del último. Cada pico nuevo
  reinicia la cuenta, y el clic lo apaga antes.
- **Umbrales sin cambios:** SALIDA ≥ 0 dBFS; MASTER > 0 dBTP.
- **Solo visual.**
- **Prueba:** por canal, se renueva con un pico nuevo, se apaga solo, 0,99 no lo enciende y el clic lo apaga.

## 14. ARP/SEQ y tonalidad — **Hecho**

**Causa (verificada).** `moveInKey` devolvía la nota pulsada tal cual cuando el grado era 0. Eso pasa en el primer paso
siempre y en muchos otros, y también en el ARP. GENERAR ya trabajaba en grados.

**Qué hace ahora:**

- La nota pulsada se ajusta a la escala antes de aplicar los grados.
- En el ARP, dos teclas que caen en la misma nota cuentan una vez.
- Escalas nuevas: dórica, frigia, lidia, mixolidia, locria, menor armónica, menor melódica, pentatónica mayor y
  pentatónica menor.

**Interruptor nuevo «Ajustar a la escala»** (apagado por defecto), para las notas que van directas al motor:

- **Empates:** la nota va hacia la 1.ª, 3.ª o 5.ª de la tónica; si ninguna lo es, hacia abajo.
- **Dos teclas en la misma nota:** suenan una vez, y la nota termina al soltar la última.
- **Con «Tonalidad de: MIDI»:** atenuado e inactivo.

**Pruebas:**

- las 11 escalas × 12 tónicas;
- ARP con Do# y Fa# pulsados en Do mayor;
- SEQ con GENERAR en Re dórica;
- comparaciones bit a bit.

## 15. Pestañas — **Hecho**

**Nuevo orden:** SAMPLE · EDICIÓN · FILTRO·MOD · MATRIZ · ARP·SEQ · FX. Se cambió con constantes con nombre
(`TabGuides::Tab`), así que las guías, la ayuda y las pruebas siguen la pestaña correcta.

**La cadena de proceso no cambia:** MIDI → ARP/SEQ (o «Ajustar a la escala») → motor (voces → expresión → FX →
volumen) → MASTER. La pestaña activa no se guarda con el proyecto.

## 16–18 y el motor A

- **Motor A:** sin cambios. Su lectura de Warp no usa las mejoras de Tonos.
- **Compatibilidad:** los proyectos antiguos adoptan las mejoras, como decidiste:
  - Tonos en B–F;
  - la expresión, que ahora actúa antes de los FX;
  - las notas de ARP/SEQ, que ahora quedan siempre en la escala.

  Al cargar, los parámetros nuevos toman su valor por defecto: Suave, CC11 y el ajuste apagado.
- **Pruebas:** ver la sección siguiente.

## Pruebas (compilación Release final)

| Prueba | Resultado |
|---|---|
| `ReanimaTests` | todo en verde |
| `ReanimaAudit` | **570 comprobaciones, 0 fallos** (eran 550). Las 20 nuevas están en `auditAudit18`: pedales, sostenuto, expresión, cambio de modo, escalas, ARP/SEQ, «Ajustar a la escala» y válvula. Para lanzarlas solas: `ReanimaAudit a18` |
| `ReanimaRtCheck` (3 samples) | todo en verde, sin reservas de memoria en el hilo de audio |
| `ReanimaResizeCheck` | 0 fallos |
| `ReanimaSnapshot` | **UI OK**, 248 comprobaciones |
| `ReanimaSnapshot … explorador` | 30 aperturas y archivos de 40–60 MB: el hilo de interfaz se para 17,8 ms como mucho |
| `ReanimaHostCheck` | un único fallo: «al reabrir conserva el tamaño» (1025 en vez de 1230) |

**Nuevas comprobaciones en `ReanimaSnapshot`:**

- piloto CLIP de 10 s;
- filamento (núcleo frente a halo);
- explorador alto;
- Sintetizador no mueve mandos.

**El fallo de `ReanimaHostCheck` no lo causan estos cambios:** el plugin instalado de antes (sha `d6717172`) falla
igual. Depende del tamaño de pantalla al reabrir.

**Herramientas nuevas:**

| Herramienta | Qué hace |
|---|---|
| `ReanimaBatch warpab` | renderiza el A/B de Warp |
| `ReanimaBatch perillas` | mide la influencia de cada knob |
| `soplido.py`, `tabla_warp.py` | miden el HNR de Warp y lo tabulan |
| `granfreeze.py` | compara Granular y Freeze |
| `resumen_perillas.py` | resume la medición de los knobs |
| `ReanimaCpuBench` con `CPUBENCH_CHORDS=1` | mide acordes de 1, 3, 4, 6 y 8 notas y notas repetidas, e indica en qué instante ocurre el peor bloque |

## Qué falta y tus decisiones

1. **Lo que queda por probar en Ableton** (el bloqueo y el arrastre ya están probados):
   - la CPU de F: motor F, Estirar ×1000, Seguir 100 %, acordes de 3 a 8 notas, con buffers de 64, 128 y 256;
   - los pedales con un teclado real.
2. **Escucha:**
   - `warp_mezcla/` frente a `warp_antes/` (Tonos);
   - `envmode/` (Remodelar / Sintetizador);
   - `granfreeze/` (Granular / Freeze);
   - la válvula Intensa.
3. **Motor D:** aprobar la tabla de cambios (Natural frente a parte híbrida, Respiración, Variación, Transitorio).
4. **Tonos en el motor A:** aplicar la mejora solo si apruebas el A/B.
5. **Motor F, 8 notas a la vez con buffer 256:** escalonar unos milisegundos el arranque de las voces (cambia el ataque)
   o dejarlo como está.

---

## Segunda ronda (29-11-2026): tus pruebas, tus decisiones y la versión 2.1.0

**Tus pruebas en Live, dadas por buenas:**

- pedales;
- válvula Intensa;
- Remodelar / Sintetizador (se conservan los dos modos);
- MATRIZ por arrastre;
- ARP/SEQ en escala;
- piloto CLIP;
- orden de pestañas;
- CPU del motor F (sin pops, 50 % de CPU como mucho);
- Warp, tras la escucha A/B.

**Cambios de esta ronda:**

1. **Motores B y D:** el selector Loop / Granular / Freeze aparece atenuado con Sustain Natural, porque solo actúa
   con Sostenido; su ayuda lo explica.
2. **A/B de Tonos en el motor A:** grabaciones en `research/auditoria18_2026-11-29/motorA_tonos_antes|nuevo`. La
   mejora es la misma que en B–F (el cello a +12 pasa de 24,7 a 33,8 dB de HNR) y Re-Pitch y Textura quedan idénticos.
   **El plugin sigue con el Tonos de antes en el motor A** hasta que lo apruebes; para probarlo, `TONOS_A=1` en
   `ReanimaBatch`.
3. **Aros verdes de la MATRIZ:** se dibujan con la geometría real del knob (`getSliderLayout`), así que quedan
   centrados. Hay captura `3_filtro_mod_arrastrando`.
4. **Escalas:** son **43** (antes 11). Se añaden blues mayor y menor, mayor armónica, frigia dominante, lidia dominante,
   alterada, lidia aumentada, dórica #4, locria natural 2, mixolidia b6, doble armónica, húngara menor y mayor,
   napolitana menor y mayor, enigmática, persa, árabe, tonos enteros, las dos disminuidas, aumentada, bebop dominante y
   mayor, hirajoshi, in-sen, iwato, kumoi, pelog, egipcia, Prometeo y cromática.
   - Los números de las 11 de antes no cambian, así que los proyectos conservan su escala.
   - Se prueba que, en las 43 escalas y con las 12 tónicas, toda nota ajustada queda en la escala.
5. **Punto de la envolvente en vivo:**
   - ahora es **blanco**;
   - **causa del rastro:** al llegar una nota nueva, el trazo anterior se descartaba sin repintar su zona, y sus
     píxeles quedaban en pantalla;
   - **corrección:** ahora se repinta esa zona y el trazo empieza de nuevo con cada nota nueva o con cada tecla pulsada
     otra vez.
6. **Logo:** aureola dorada sobre la A con la que empieza «ANIMA», y la versión con «v».
7. **Presets:** se conservan «CC de expresión» y «Ajustar a la escala» al cambiar de preset, porque son ajustes de
   cómo tocas.
8. **Versión 2.1.0**, en el plugin, en el instalador de Mac y en el .dmg.

## Presets: de 206 a 250

**Método.** Los 250 presets se tocaron sobre 4 samples (pluck, cello, voz y piano) con la frase de siempre:

- do central sostenido;
- do grave;
- do agudo;
- acorde de 4 notas;
- cola.

En cada preset se midieron:

- sonoridad (LUFS EBU R128);
- pico real (dBTP);
- estéreo;
- DC;
- cola;
- CPU;
- parecido con el preset más cercano.

Para medir se usa `research/presets/auditar_presets_par.py`, el script de siempre repartido en 12 procesos.

**Primera medición: 112 presets con avisos.** La mayoría eran desniveles de 3 a 8 dB tras los cambios de los motores.
Rotos de verdad:

- **«Ascenso imposible»:** empezaba dos octavas abajo con 4 s de ataque, y en las notas graves sonaba por debajo de lo
  audible. Ahora sube desde una octava y media, con 1,5 s de ataque.
- **«Voces del más allá»:** el sample invertido y ralentizado cuatro veces empezaba por segundos de su cola casi
  silenciosa. Ahora va una octava abajo, con Warp Textura.
- **Tres de los nuevos**, «Barrido de textura», «Radio lejana» y «Amanecer lento»: estaban casi mudos y se corrigieron
  sus filtros y ataques.

**Nivel común.** Una tabla nueva, `Source/FactoryLevels.inc`, que genera `nivelar250.py`, suma a la Ganancia de cada
preset su ajuste en dB. El objetivo es −24,5 LUFS, sin pasar nunca de −1,5 dBTP.

**Segunda medición: 42 avisos, mediana global −24,5 LUFS.** Quedan dos tipos de aviso:

- presets percusivos limitados por el pico: no pueden subir más sin pasar del techo;
- pads de ataque lento o invertidos, cuyo nivel depende mucho del sample.

**44 presets nuevos** (`research/presets/banco250.py` → `Source/FactoryBank2.inc`). Usan funciones que ningún preset
usaba:

- ARP/SEQ en escalas (dórica, pentatónica, blues, frigia dominante, hirajoshi);
- Warp Tonos y Textura;
- Movimiento y Vel → Ataque;
- granos coherentes y a tempo;
- Seguir y Congelar en el motor F;
- filtro Armónico;
- fuente Expresión;
- sidechain;
- válvula Suave e Intensa.

Por tipo:

| Tipo | Presets |
|---|---|
| Rítmicos | 8 |
| Instrumentos | 8 |
| FX | 7 |
| Drones | 7 |
| Pulsados | 7 |
| Ambient | 7 |

## Tercera ronda (29-11-2026): aureola, dados y calibrado de teclado

1. **Aureola:** mide la mitad, va centrada sobre el trazo real de la A (antes se centraba con su avance y el
   espaciado, lo que la empujaba a la derecha) y queda a 1,6 px de su vértice. Se dibuja en las unidades de la
   cabecera, así que escala con la ventana (captura `0_logo_x3`).
2. **Dados:**
   - **El dado de sonido** (`Randomizer.cpp`) elige primero uno de 10 tipos (pad, pluck, teclado, bajo, lead, drone,
     percusión, textura, rítmico, lo-fi) y orienta hacia él el motor, la envolvente, la voz, el filtro, la modulación
     y los efectos.
   - Usa ahora el filtro Armónico y el seguidor, la válvula Suave e Intensa, Movimiento, Vel → Ataque, granos
     coherentes y a tempo, Seguir y Congelar, ancho del drone, Mecanismo con Adaptar, LFO Drift, Retrig y Suavidad,
     las fuentes Expresión y Macro, los destinos Drive, Fino, Velocidad de LFO, Transitorio, Respiración y Spray,
     cuatro rutas, EQ, filtro de efectos, Utility, cuatro efectos en Main y el arpegiador.
   - **Generar y los dados de carril** (`StepSeq::generate`) eligen un estilo por carril:
     - **Paso:** 6 ritmos, entre ellos euclídeo, four-on-the-floor, síncopa, pregunta-respuesta y puntillo.
     - **Nota:** 7 formas de melodía (escalas arriba y abajo, péndulo, nota pedal, motivo y respuesta, paseo).
     - **Octava:** 4 variantes. **Velocidad:** 5 acentos. **Gate:** 4. **Repetir:** 3.
     - Con Generar, a veces un carril toma otra longitud (polirritmia).
   - Los presets y el dado conservan la tonalidad de la canción (KeySource, KeyRoot y KeyScale), salvo un preset que
     fije la suya.
3. **Calibrar teclado MIDI**, con el icono de teclado junto a A/B:
   - **Lo que se tomó de cada referencia:**
     - de Arturia Piano V3, la calibración guiada que crea tu curva de velocidad;
     - de Omnisphere, las curvas predefinidas y la edición con Pendiente, Desplazamiento y Punto de control.
   - **Velocidad:** la nota más suave y la más fuerte de tu teclado (la calibración guiada las encuentra con 5 notas
     de cada), la curva entre −1 (suave) y +1 (dura), y la salida mínima y máxima. Hay curvas predefinidas: Lineal,
     Suave, Dura y Fija.
   - **Presión** (de canal y polifónica): dónde empieza, dónde está llena y su curva, con su propia calibración (4 s
     apretando a fondo).
   - Gráficas en vivo con la última nota y la presión que llegan («entrada → salida»), perfiles con nombre y un
     interruptor para comparar.
   - **Dónde se aplica:** en el procesador, antes de todo lo demás. El audio lee dos tablas de 128 valores ya
     calculadas, sin calcular nada ni reservar memoria. Se guarda en el ordenador para todas las instancias y
     proyectos. Las herramientas de prueba lo ignoran (`loadKeyboardCalibration = false`).
   - **Pruebas:** rango, curva, presión, guardado; y en el plugin, notas y presión calibradas, mientras que sin
     calibrar o apagado llegan tal cual.
