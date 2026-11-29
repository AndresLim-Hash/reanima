# Motor A · Reconstrucción: prolongación estable del sostenido (28-11-2026)

Estado: **integrado en el código con la cama aditiva (método 1) por defecto. NO instalado y SIN commit.** El motor anterior queda entero en el código: `Reconstruct::bedMethod = 0` lo recupera tal cual (comprobado bit a bit).

Escucha A/B: `release/escucha_motorA_2026-11-28/` (con LEEME.txt).
Material: `research/motorA_2026-11-28/`:
- `suite.py`: batería de renders;
- `analiza.py` y `compara.py`: medidas;
- `escucha.py`: carpeta de escucha;
- `investigacion.md`: fuentes;
- `diagnostico.md`.

Herramienta nueva: `ReanimaEngineALab` (`tests/EngineALab.cpp`), que renderiza notas con su propio inicio y fin (también pedal) y vuelca las camas.

**Especificación del usuario (fase 0, 28-11):**
- probar el «timbre del punto» y el «congelado»;
- Re-Pitch sigue siendo el sampler clásico; el Warp Tonos debe mantener la misma duración (revisar);
- conservar los batidos reales y no añadir ninguno;
- seguir el vibrato si es regular y, si no, mantener la afinación media estable;
- el ruido, el propio del sample y estable;
- release con el color del final real del sample;
- misma tecla repetida sin anulaciones;
- estéreo como el del sample;
- el motor nuevo para todos los proyectos;
- elección automática sin controles nuevos;
- la carga puede tardar lo que haga falta;
- duraciones de prueba de 2, 5 y 10 s;
- tres samples por familia.

---

## 1. Diagnóstico

Detalle en `research/motorA_2026-11-28/diagnostico.md`. En resumen, las fluctuaciones nacen **dentro de la «cama»** (el audio reconstruido que el motor A usa cuando el sample no da más de sí), no en la lectura de cada voz:

1. **Temblor de fase aleatorio de ±5 cents** en cada armónico y en cada trama del *phase vocoder* (`jitterCents = 5`). Medido en la prolongación: 9,9 cents de desviación de frecuencia por armónico (mediana de 24 samples). Es un pequeño chorus aleatorio dentro de cada nota.
2. **Vaivén periódico del timbre** (`wander`): la cama recorre las tramas del tramo de ida y vuelta con dos senos (cada ~1,6 y ~4 s). Medido: los armónicos varían 1,9 dB, frente a 1,0 dB en el tramo original (que además decae).
3. **Fases nuevas en cada trama** para todo lo que no es un pico tonal fuerte: los armónicos débiles y los lóbulos se convierten en «arenilla». Medido: 1,8 dB más de energía fuera de los armónicos que el original.
4. En acordes y notas repetidas, los armónicos que coinciden entre notas suman con una fase que cambia al azar: subidas y bajadas aleatorias.

## 2. Pitch y velocidad de lectura (la hipótesis del usuario)

- Cada voz lee el sample y las camas con el mismo paso (`2^(semitonos/12) × frecuencia del sample / frecuencia del host`) y la misma interpolación sinc. La afinación medida de cada nota coincide con la del sample (unos pocos cents, igual que el original).
- **El acorde es exactamente la suma de sus notas sueltas:** residuo de −145 dB en intervalos y en acordes de 4, 6 y 8 notas. Las voces no se interfieren en el código. La única excepción (−30 dB, solo con 8 notas en dos plucks) es la protección de nivel de salida cuando la suma pasa de 0 dBFS, no una interacción.
- **Conclusión: la hipótesis es cierta en el efecto pero no en el mecanismo.** No hay puntos de prolongación desalineados por la velocidad. Pero como la cama de cada voz tiembla y va y viene al azar, cada nota lo hace a su propio ritmo (el de su velocidad de lectura), y los armónicos que coinciden entre notas suman al azar. La corrección está en la cama, no en la lectura.
- **Efectos naturales que se conservan:**
  - transponer cambia el timbre y la duración en Re-Pitch, como un sampler clásico;
  - las quintas y terceras temperadas baten a ritmos fijos;
  - dos copias de la misma nota suman de forma fija.
- **Warp «Tonos»** (misma duración en cualquier nota): ya existe y cumple. Duración hasta −40 dB en las notas 48, 60 y 72, sin tocar el ADSR: idéntica (±2 %) en 20 de 24 samples. Excepciones en colas: `cello_pizz` (un 33 % más corta en +12), `ep_keys_dark` (un 20 % más larga), `pluck_magnifico` (un 13 %) y la guitarra Karoryfer (0,3 s, no concluyente). No se ha tocado; queda como posible ajuste aparte.

## 3. Arquitectura y puntos débiles

[`diagnostico.md`](../research/motorA_2026-11-28/diagnostico.md) recoge el recorrido completo.

**Lo que funciona y se conserva:**
- la lógica de ganancias (`rebuildGains`), el fundido entre original y cama según la coherencia, y las dos camas (brillante y oscura) mezcladas según el nivel (el «timbre del punto»);
- la alineación de fase entre cama y original (`lineUp`), el release y la lectura sinc;
- Warp; y que, con el ADSR detectado, el motor toque el archivo tal cual.

**Lo que se cambia:** solo cómo se construye la cama (`Reconstruct::makeBed`).

## 4. Investigación

Con fuentes en [`investigacion.md`](../research/motorA_2026-11-28/investigacion.md):
- phase vocoder con bloqueo de fase (Laroche y Dolson);
- SMS, sinusoides más residuo (Serra);
- modelo de ancho de banda aumentado (Loris);
- PSOLA;
- extracción de ciclos y wavetables;
- búsqueda de puntos de bucle;
- DDSP.

## 5. Productos y proyectos

En [`investigacion.md`](../research/motorA_2026-11-28/investigacion.md), con sus licencias. No se copia código de terceros: la cama aditiva se escribe desde cero con técnicas públicas.

## 6. Resultados A/B

**Batería** (`suite.py`):
- **Samples:** 24, tres por familia (plucks, pianos acústicos, eléctricos y órgano, teclados, cuerdas, vientos, bajos y voces), de la biblioteca y de Iowa, VSCO y Karoryfer (`research/motorA_2026-11-28/lista.csv`).
- **Casos por sample (26):**
  - el original;
  - la nota mantenida 2, 5 y 10 s;
  - 13 notas sueltas de −24 a +24 semitonos;
  - octava, tercera, quinta y séptima;
  - acordes de 4, 6 y 8 notas en varios registros;
  - la misma tecla repetida con pedal;
  - una nota repetida sobre un acorde mantenido.
- **Condiciones iguales:** 48 kHz, bloque 64, SUSTAIN 0,7, caída 0, RELEASE 1 s, velocidad 0,8, sin Mecanismo y sin la etapa MASTER.
- **Versiones:**
  - **A**, el motor actual;
  - **B**, aditiva congelada;
  - **C**, aditiva con la evolución del tramo;
  - **D**, el motor actual sin temblor ni vaivén.

En total, 2.496 renders.

**Medidas** (`analiza.py`, en la parte prolongada, de 3 a 9,8 s de la nota de 10 s; acordes de 2 a 4,8 s). Para cada sample se mide:
- la desviación del nivel y de cada armónico (ponderada por energía) tras quitar la tendencia;
- el temblor de frecuencia;
- la afinación;
- la energía fuera de los armónicos;
- el estéreo;
- el peor hueco del paso del original a la cama;
- los acordes y la repetición.

**Medianas de los 24 samples** («orig.» es el tramo del sample del que sale la cama; ahí el sonido además decae):

| Medida | A actual | **B aditiva congelada** | C con evolución | D sin temblor | orig. |
|---|---|---|---|---|---|
| Armónicos: variación (dB) | 1,86 | **0,14** | 1,21 | 0,11 | 1,05 |
| Armónicos: temblor de afinación (cents) | 9,87 | **0,25** | 0,26 | 0,70 | 4,69 |
| Nivel: variación (dB) | 0,78 | **0,20** | 0,57 | 0,14 | 1,04 |
| Afinación de la prolongación (cents) | −1,60 | **−0,96** | −0,97 | −1,84 | −0,92 |
| Energía fuera de los armónicos (dB) | −15,8 | **−18,1** | −18,0 | −20,2 | −17,5 |
| Estéreo lado/medio (dB) | −12,1 | **−12,7** | −12,7 | −12,7 | −12,6 |
| Peor hueco en el paso original → cama (dB) | −3,1 | **−1,7** | −2,2 | −1,7 | |
| Quinta: armónicos (dB) | 1,67 | **0,31** | 1,20 | 0,29 | |
| Acorde de 4: armónicos (dB) | 1,75 | **0,60** | 1,19 | 0,56 | |
| Acorde de 8: armónicos (dB) | 1,89 | **0,94** | 1,45 | 1,13 | |
| Misma tecla repetida con pedal (dB) | 2,78 | **0,27** | 0,99 | 0,30 | |

**Por familias** (armónicos en la parte prolongada; en cada casilla, A / **B** / C / D):

| Familia | nota sola: armónicos (dB) | acorde de 4 (dB) | misma tecla con pedal (dB) | temblor de afinación (cents) |
|---|---|---|---|---|
| 1_plucks | 5.23 / **0.29** / 1.80 / 0.09 | 4.18 / **0.83** / 2.23 / 0.42 | 3.35 / **0.28** / 1.75 / 0.04 | 28.55 / **0.67** / 0.70 / 0.76 |
| 2_pianos | 0.55 / **0.05** / 0.36 / 0.04 | 0.46 / **0.33** / 0.53 / 0.25 | 3.11 / **0.13** / 0.50 / 0.37 | 1.69 / **0.09** / 0.09 / 0.34 |
| 3_electricos | 2.81 / **0.12** / 1.38 / 1.03 | 3.13 / **0.25** / 1.07 / 0.69 | 2.14 / **0.07** / 1.07 / 0.32 | 21.79 / **0.87** / 0.44 / 1.27 |
| 4_teclados | 1.75 / **0.08** / 1.18 / 0.12 | 2.06 / **1.39** / 1.28 / 1.32 | 3.05 / **1.09** / 1.15 / 0.47 | 9.98 / **3.74** / 3.04 / 1.78 |
| 5_cuerdas | 2.68 / **0.24** / 1.74 / 1.29 | 1.16 / **0.31** / 1.15 / 0.97 | 2.38 / **2.27** / 2.32 / 2.47 | 10.69 / **0.61** / 5.94 / 0.96 |
| 6_vientos | 1.98 / **0.97** / 2.26 / 0.03 | 1.92 / **1.57** / 2.23 / 0.85 | 2.78 / **0.46** / 0.83 / 0.07 | 5.77 / **0.96** / 7.00 / 0.12 |
| 7_bajos | 0.41 / **0.07** / 0.42 / 0.03 | 1.01 / **0.21** / 0.68 / 0.13 | 0.71 / **0.04** / 0.07 / 0.01 | 5.50 / **0.25** / 0.13 / 0.48 |
| 8_voces | 3.72 / **0.22** / 1.28 / 0.16 | 4.09 / **0.99** / 1.92 / 0.40 | 3.01 / **0.47** / 1.21 / 0.48 | 14.36 / **0.15** / 0.23 / 0.18 |

(En cuerdas, la repetición casi no cambia porque el violín dura 13 s y la parte medida aún es el original.)

**Notas por versión:**
- **D**, la corrección mínima del motor actual, es tan estable como B pero **desafina** los sonidos cuyo tono se mueve: congela la afinación de un único instante del tramo. Medido: −20 cents en `pluck_zen` (el original da −2), −40 en `voz_ah_zen`, +31 en `ep_keys_dark` y −25 en `synth_rexxar`. Además limpia de más el ruido propio (−20,2 frente a −17,5 dB). No cumple «pitch correcto».
- **C** mantiene la afinación de B y devuelve a los armónicos el movimiento de nivel del tramo original (1,2 dB, como el original, 1,05). Si gusta más que B es una cuestión de oído.
- **B** cumple todos los criterios medibles: estabilidad, afinación del original, ruido propio en su proporción, estéreo del original, acordes y repeticiones estables y transición más limpia.

**Casos con algún empeoramiento de B frente a A:**
- **Flauta con vibrato:** B reproduce el vibrato regular del sample (lo pedido), y la medida lo cuenta como variación.
- **`pluck_magnifico` y `synth_rexxar`:** desvíos de afinación de 13–28 cents en alguna nota. Son sonidos de voces desafinadas entre sí: B las conserva separadas y la medida toma la más fuerte. Hay que comprobarlo de oído.
- **`piano_clean_soft`:** +2 dB de energía fuera de los armónicos, más cerca del original (−17,5).

**Pendiente: la escucha del usuario** en `release/escucha_motorA_2026-11-28/`, con volumen igualado y sin normalizar.

## 7. Ventajas y limitaciones

**Ventajas de B (cama aditiva):**
- Cada armónico real del sample es una sinusoide de frecuencia, nivel, fase y estéreo constantes, medidos sobre todo el tramo; nada se mueve al azar.
- Los batidos reales (cuerdas dobles de piano, voces de un conjunto) se conservan como componentes separadas con su batido fijo.
- El vibrato regular se reproduce con su ritmo y profundidad. El movimiento irregular de un solo sonido se queda en la afinación media. Se distingue porque en una sola fuente todos los armónicos se mueven juntos y en un conjunto cada uno se mueve por su lado.
- El ruido del sample se conserva con su espectro y su coherencia estéreo, estacionario y sin pulsos.
- El bucle es una potencia de dos con cada parcial en un número entero de ciclos: sin costura.
- No hay componentes inventadas: solo picos que se mantienen en el 60 % de las tramas, 12 dB sobre su suelo local.

**Limitaciones:**
- La prolongación es «una foto estable» del tramo (B). Si se quiere vida, C la toma del propio sample.
- El color sigue dependiendo de las dos camas (brillante y oscura) mezcladas según el nivel, como antes.
- Un vibrato irregular no se imita: queda la afinación media (lo pedido).
- En sonidos de varias voces desafinadas, el «tono» medido puede variar según la nota.
- Las camas tienen ~11 s: un ciclo de evolución en C, o un batido lento, se repite cada ~11 s.

## 8. Recomendación

- **Integrar B** (hecho en el código: `Reconstruct::bedMethod = 1`), que mejora todas las familias en todas las medidas de estabilidad sin desafinar.
- **Pasar a C** (`bedMethod = 2`) si al escuchar se prefiere algo más de vida. Es un cambio de una constante.
- **No integrar D:** desafina.
- **Volver al motor anterior:** `bedMethod = 0`, comprobado idéntico bit a bit.
- No hacen falta controles nuevos: el comportamiento se adapta solo (vibrato regular, movimiento conjunto, componentes separadas).

## 9. CPU, memoria y latencia

- **Al tocar:** sin cambios. La cama se lee igual que antes (audio pregrabado, la misma interpolación); ni reservas de memoria ni cálculos nuevos en el hilo de audio; sin latencia.
- **Al cargar:** la cama aditiva se calcula en el hilo de carga, como la anterior. Medido en la carga completa de un sample: de +0,05 a +0,35 s; los samples con vibrato regular, ~1 s tras optimizar el coseno con tabla.
- **Memoria:** cada cama pasa de ~8 s a una potencia de dos (2^19 muestras: 10,9 s a 48 kHz, 11,9 s a 44,1 kHz). Unos +5 MB por sample cargado (camas brillante y oscura y su copia intercalada para Warp).
- **Tiempo real** (`ReanimaRtCheck`, tres samples, todos los motores, Warp, FX y ARP): **0 reservas de memoria** en el hilo de audio.

## 10. Riesgos y comprobaciones

- **Otros motores (B–F), LOOP, otras frecuencias y motor A con el ADSR detectado:** prueba nula de 19 casos de `nulltest.sh` (cama vieja frente a nueva con `CPUBENCH_BED`): **idénticos bit a bit**. Las camas solo las usa el motor A cuando el ADSR pide más de lo que el sample tiene, también en modo Sintetizador.
- **Integración con el panel de envolvente** (`integracion.py`):
  - 120 casos con 4 samples;
  - ADSR corto, largo, medio, con caída y en modo Sintetizador;
  - staccato con notas entrando y saliendo, y acorde de 8 notas;
  - 44,1 kHz con bloque 16, 48 kHz con bloque 64 y 96 kHz con bloque 512.

  Resultado: sin valores inválidos ni clics nuevos. Los únicos «saltos» detectados están al final del release, a −110/−130 dB, y existen igual en el motor anterior. En modo Sintetizador el pico de la voz sube 1,3 dB (otra forma de onda con el mismo volumen medio).
- **Pruebas:**
  - `ReanimaTests`: 155 superadas, 0 fallos (con el equipo libre; con carga, fallaban al azar 2 o 3 pruebas de tiempo de otros motores);
  - `ReanimaAudit`: **550 comprobaciones, 0 fallos** (tras corregir la medida del release, ver abajo);
  - `ReanimaHostCheck` (el VST3 cargado como en un DAW, 8 instancias): OK.
- **Cambio en la auditoría (`tests/Audit.cpp`, release).** La primera pasada dio 20 fallos en «soltar la tecla no golpea» (+3,5 dB) y «la caída no es un corte» (12,3 dB en 5 ms). Se investigó (`research/motorA_2026-11-28/audit_rep/`) y era la medida, no el sonido:
  - con ventanas de 4–5 ms, más cortas que un ciclo del tono de prueba de 110 Hz, la medida depende de en qué punto del ciclo cae;
  - la cama nueva conserva la forma de onda real del sample, que varía 7,3 dB entre ventanas de 5 ms sin soltar nada; la antigua la desordenaba;
  - el mismo cálculo donde no se suelta nada da 3,49 dB (frente a 3,47 al soltar);
  - con el motor anterior, la medida ya oscilaba entre −4,7 y +2,6 dB según el instante y pasaba por casualidad.

  Con ventanas de un ciclo completo, las dos camas dan lo mismo: ningún golpe (de −0,1 a −0,6 dB) y una caída de 9,1 dB por ciclo. La prueba mide ahora en ciclos completos con los mismos umbrales. La caída máxima de 12 dB se cuenta en un ciclo (9 ms) en lugar de en 5 ms, algo más permisivo; ambas camas quedan muy por debajo (9,1 dB).
- **Riesgo de carácter:** B es más «quieto» que el motor actual: deja de tener su chorus aleatorio. Es lo que se pidió, pero hay que confirmarlo de oído. Si gusta más algo de vida, C.
- **Proyectos guardados:** sonarán con la cama nueva en la parte prolongada (decisión del usuario: «nuevo en todo»). Con el ADSR detectado no cambia nada.
- **Mac:** no compilado.

---

# Ronda 2 (29-11-2026): perfeccionar B y C

**Encargo:**
- B suena estable pero «crispy», áspera, granulosa, robótica y sin movimiento;
- C tiene más vida, pero su movimiento suena a bucle.

**Respuestas del usuario:**
- vida, la del propio sample, sin repetición reconocible;
- variación pseudoaleatoria fija, aceptada si no supera lo que el sample hace;
- cada nota de un acorde a su aire;
- notas de 5 s y 30 s, acordes de 10 s;
- 2 samples por familia;
- recursos: lo que suene mejor;
- el ruido, el del sonido asentado.

**Estado: todo en el laboratorio, nada integrado.** El plugin sigue con B (`bedMethod = 1`). B y C están intactas y comprobadas idénticas bit a bit.

## Qué causa la aspereza de B (comprobado)

Se usa una medida nueva de aspereza (`research/motorA_2026-11-28/aspereza.py`): la aproximación psicoacústica a la «roughness», es decir, la fluctuación de la envolvente entre 15 y 150 Hz en bandas críticas. Comprobada con señales de prueba: un seno da 0; un batido de 30 Hz, 0,31; un batido de 2 Hz, 0,01.

1. **Fases congeladas.** B congela la relación de fase entre los armónicos de un instante. Donde varios armónicos comparten banda en el oído (por encima del 5.º, y casi todos en un bajo), forman una pulsación fija a la frecuencia de la nota, siempre igual: zumbido y sensación de máquina. Medido con la cama separada en armónicos solos y ruido solo (`diag/`): la parte armónica sola es la más áspera:

   | Sample | Armónicos solos | Cama completa |
   |---|---|---|
   | `bajo_fl_ab` | 5,1 | 3,7 |
   | `piano_clean_soft` | 1,9 | 0,30 |
   | `cello_pizz` | 1,5 | 0,47 |
   | `ep_dream` | 1,2 | 0,79 |

2. **Ruido del residuo del ataque.** El ruido se tomaba justo tras el ataque. En algunos samples ese tramo arrastra ruido del golpe o del soplo que el sonido asentado ya no tiene (en `voz_ahh`, unos 10 dB más).
3. **B también se repite.** En una nota de 30 s, B se parece a sí misma un 93 % a los 11,9 s (la longitud de su cama): el ruido y los batidos internos vuelven exactos. C, un 98 % (su ir y volver).

## Qué causa el bucle de C (comprobado)

C recorre el movimiento real del tramo (0,3–1,2 s) hacia delante y hacia atrás: un patrón de 0,6–2,4 s que se repite sin cesar. Además, la cama entera se repite cada 11,9 s.

## Prototipos (en `Reconstruct.cpp`, métodos de laboratorio 4–8)

| Nº | Nombre | Qué hace | Qué problema ataca |
|---|---|---|---|
| 4 | B suave | Ruido del sonido asentado (en cada frecuencia, el menor entre el tramo inicial y el posterior: solo se quita, nunca se añade). Los armónicos altos no separables derivan entre sí 0,05–0,25 Hz (menos de 0,5 cents). Cama de ~45 s | Aspereza por fase congelada, ruido del ataque, bucle de B |
| 8 | B fases repartidas | Como 4, sin deriva: solo cambia la alineación de fase de los armónicos altos | Separar el efecto de la fase |
| 5 | B con vida | 4 + movimiento lento por armónico (0,05–0,5 Hz), que no se repite, con la profundidad medida en el sample (máximo ±1,5 dB); la mitad del movimiento es común a todos | Falta de vida de B |
| 6 | C sin bucle | El movimiento real de C, en trozos de medio tramo (hacia delante o hacia atrás) encadenados en un orden fijo pero no repetitivo, con fundidos | Bucle de C |
| 7 | Híbrido | Cuerpo (armónicos 1–3) quieto como en B; por encima, el movimiento real del sample como en 6; ruido asentado y deriva como en 4 | Las dos cosas a la vez |

**En todos los que se mueven:**
- **cada nota de un acorde se mueve a su aire.** Empieza en un punto distinto de la cama, fijo por tecla y golpe, elegido entre los puntos donde los armónicos vuelven a estar en fase (calculados al cargar). Así el empalme con el original sigue en fase;
- **los armónicos muy juntos se mueven juntos** (si no, cambiaría su batido y sonaría más áspero);
- **los armónicos débiles** (−40 dB), cuya medida no es fiable, **no se mueven**;
- **el movimiento se limita a ±3 dB.**

Estas tres últimas reglas salieron de la primera pasada, que empeoraba `ep_keys_dark`, `cello_pizz` y `synth_dirty`.

## Resultados (16 samples, 2 por familia; mismas condiciones que la ronda 1)

Medianas. Aspereza en la nota de 30 s (de 3 a 29,5 s) y en la de 5 s; «vida» = desviación lenta del nivel por bandas; «repetición» = máxima semejanza consigo misma desplazada 0,5–14 s (1 = bucle).

| | B | C | B suave | B fases | B con vida | C sin bucle | **Híbrido** |
|---|---|---|---|---|---|---|---|
| Repetición | 0,93 | 0,98 | 0,13 | 0,13 | 0,41 | 0,20 | **0,15** |
| Aspereza, 30 s | 0,178 | 0,178 | **0,152** | 0,151 | 0,157 | 0,225 | 0,176 |
| Aspereza, 5 s | 0,282 | 0,280 | 0,267 | 0,268 | 0,238 | 0,242 | **0,238** |
| Aspereza en agudos, 30 s | 0,300 | 0,306 | 0,318 | 0,317 | 0,294 | 0,289 | **0,282** |
| Vida (dB) | 0,35 | 0,64 | 0,33 | 0,35 | 0,71 | 0,54 | 0,41 |
| Estabilidad de armónicos (dB) | 0,175 | 1,24 | **0,099** | 0,099 | 0,50 | 0,46 | 0,104 |
| Nivel (dB) | 0,205 | 0,56 | **0,155** | 0,157 | 0,39 | 0,40 | 0,160 |
| Acorde de 4 (dB) | 0,38 | 1,34 | **0,36** | 0,36 | 0,91 | 0,60 | 0,38 |
| Acorde de 8 (dB) | 0,98 | 1,60 | 0,96 | 0,95 | 1,29 | 1,09 | **0,93** |
| Misma tecla con pedal (dB) | 0,40 | 1,11 | **0,30** | 0,30 | 0,32 | 0,62 | **0,30** |
| Hueco en el empalme (dB) | −1,48 | −1,73 | −1,28 | −1,33 | −1,31 | −1,72 | **−1,22** |
| Afinación (cents) | −0,85 | −0,85 | −0,68 | −0,68 | −0,27 | −0,28 | −0,29 |
| Ruido fuera de los armónicos (dB) | −18,1 | −18,0 | −21,1 | −21,1 | −21,0 | −17,8 | −21,1 |

El estéreo (lado/medio −12,8 dB) y la compatibilidad mono (−0,22 dB) salen iguales en todas.

**Por samples (aspereza en la nota de 30 s):**
- Clara mejora de B suave y del Híbrido:
  - `bajo_fl_ab`: 1,18 → 0,95 / 1,04;
  - `voz_ahh`: 0,23 → 0,11;
  - `flauta`: 0,22 → 0,09 / 0,18;
  - `trombon`: 0,15 → 0,10;
  - `cello_iowa`: 0,10 → 0,04;
  - `ep_keys_dark`: 0,16 → 0,13 (B suave).
- Empeoran algo:
  - `cello_pizz`: 0,14 → 0,17 (B suave) y 0,27 (Híbrido, B con vida);
  - `piano_clean_soft`: 0,19 → 0,22;
  - `ep_dream`: 0,03 → 0,07 (muy baja en todas);
  - `strings_stab`: +0,02–0,04.

**Efectos secundarios detectados:**
- **Menos ruido en algunos samples** con el ruido del sonido asentado (`voz_ahh`, −10 dB; `cello_pizz`, −8 dB). Es lo pedido (quitar el residuo del ataque), pero puede cambiar el carácter «aéreo» de una voz. Hay que comprobarlo de oído.
- **B con vida** se repite algo (0,41). Su movimiento es una suma de pocas ondas lentas y desordena los acordes (0,91 dB).
- **C sin bucle** es la más áspera (0,225), porque conserva el ruido y las fases de C.
- **Las variantes que se mueven:** algo más de un segundo de carga.
- **Memoria:** con camas de ~45 s, **unos 67 MB por sample cargado** (frente a 17 MB de B; a 96 kHz, el doble). Es el coste más alto de esta ronda.

## Valoración (medida; pendiente de la escucha del usuario)

- **Ninguna variante mejora en todo a la vez:**
  - **B suave** es la más estable y la menos áspera de media, sin bucle, pero no tiene más vida que B;
  - **el Híbrido** tiene la mejor combinación: estabilidad, acordes y repeticiones como B suave; algo más de vida (0,41 frente a 0,35); sin bucle; el mejor empalme y la menor aspereza en la nota de 5 s y en agudos. Su punto débil es `cello_pizz` y, en parte, `piano_clean_soft`;
  - **C sin bucle** y **B con vida** quedan por detrás en estabilidad y en acordes.
- **Propuesta provisional:** el Híbrido como candidato a versión definitiva, con B suave como alternativa si al escuchar se prefiere menos movimiento. La decisión es del usuario, de oído.
- **Por comprobar de oído** (no se puede verificar midiendo):
  - si la deriva de fase y el ruido asentado quitan de verdad lo «crispy»;
  - si el movimiento del Híbrido suena orgánico o a efecto;
  - si el ruido reducido en voces le quita naturalidad.

## Propuestas aún no probadas

- **Memoria.** En lugar de camas de 45 s, varias camas cortas con las mismas fases y distintos niveles por armónico, mezcladas despacio en tiempo real por cada voz. No se repetiría nunca y gastaría ~4 veces menos memoria, a cambio de algo de CPU y de reescribir la lectura de la cama (también en Warp). Merece la pena si gana el Híbrido o B con vida.
- **Ruido sincronizado con el ciclo.** En arco y soplo reales, el ruido late con cada ciclo de la nota; un ruido estacionario puede sonar «separado» del tono. No se ha medido.

**Escucha:** `release/escucha_motorA_ronda2_2026-11-29/` (con LEEME.txt):
- `finalistas/`: 4 samples × 4 casos × 5 versiones;
- `igualado/`: 16 samples × 7 casos × 7 versiones;
- `sin_normalizar/`.

---

# Ronda 3 (29-11-2026): más carácter del sample, sin salto en el empalme

**Veredicto del usuario sobre la ronda 2:** B suave, B con vida y el Híbrido le gustan mucho, pero la parte prolongada «se limpia en exceso»: pierde carácter del sonido original y se nota el paso de la caída natural del sample a la parte remodelada. Se oye en todo, y sobre todo en las voces. Pide un punto intermedio: lo que funciona de B suave y del Híbrido, conservando más carácter y sin salto.

**Estado: todo en el laboratorio, nada integrado.** El plugin sigue con B (`bedMethod = 1`). Los métodos 1, 4 y 7 siguen idénticos bit a bit a los de la ronda 2 (comprobado).

## Qué se pierde (medido)

Lista nueva: `research/motorA_2026-11-28/lista_r3.csv` (7 voces y 10 instrumentos). Para medir el empalme, el laboratorio puede renderizar la parte original y la cama por separado (`stem=1` / `stem=2`). Medida nueva: `caracter.py`, que compara la cama con el cuerpo real del sample (su parte mantenida):

| Rasgo (voz_ahh_femenina) | Sample real | B suave / Híbrido |
|---|---|---|
| Temblor de afinación (variaciones de más de 1 Hz) | 8,8 cents | 0,1 cents |
| Titileo de volumen (rápido, 3–20 Hz) | 2,5 dB | 0,2 dB |
| Ruido entre armónicos | −21,6 dB | −21,9 dB |

1. **Microafinación y titileo.** Una voz que se mantiene tiembla unos cents sin parar, y su volumen titila. Las camas fusionaban esos movimientos en una afinación media y quedaban congeladas. Es lo «limpio en exceso».
2. **El salto.** Con SUSTAIN 0,7 y caída 0, la cama domina pronto, entre 0,3 y 1,3 s, porque el sample real va bajando. Se pasa de una voz viva a una voz congelada.
3. **El ruido no era el problema principal.** El ruido asentado de la ronda 2 queda cerca del real en la mayoría de los samples (±2 dB). Excepción: `voz_whoo`, unos 4 dB por debajo.
4. **La aspereza del propio sample**, en su parte mantenida, es mayor que la de cualquier cama: `voz_ahh`, 0,229 (Híbrido 0,113); `piano_clean_soft`, 0,436 (0,219); `cello_iowa`, 0,102 (0,035). Las camas eran más lisas que el original.
5. **El carácter debe tomarse del cuerpo, no del principio.** Justo tras el ataque, la voz oscila 35–55 cents: es la entrada de la nota. Mantenida, solo oscila 4–9 cents.

## Prototipos (métodos de laboratorio 13–19)

Al Híbrido (7) o a B con vida (5) se les añade el **carácter del sample**, medido en su cuerpo (desde 0,3 s tras el inicio de la región hasta el final útil):

- **Microafinación.**
  - Se sigue la afinación de todos los armónicos fuertes a la vez, promediados por potencia y buscados cerca del fotograma anterior. Se toma solo el temblor de más de 2 Hz, así que la afinación media sigue estable.
  - El temblor se coloca en trozos del propio sample, en un orden que no se repite, como el movimiento del Híbrido.
  - Se aplica como deformación del tiempo de la fase, igual para todos los armónicos, que siguen siendo armónicos entre sí.
  - Con vibrato regular, el vibrato sigue igual y se añade el resto del temblor.
- **Titileo.** El nivel del sonido entero, en tramos de ciclos completos (al menos 256 muestras) y sin su movimiento lento, en los mismos trozos. Afecta a los armónicos y al ruido, con un máximo de ±3 dB.
- **Ruido del cuerpo.** Mínimo, frecuencia a frecuencia, entre el ruido del cuerpo y el del tramo inicial. En la práctica queda a ±1 dB del ruido de la ronda 2.
- **Solo hay microafinación si el sample es una sola fuente.**
  - Prueba: las pistas de afinación de los armónicos impares y de los pares, suavizadas unos 50 ms, deben moverse juntas (correlación > 0,4), o el tono apenas debe moverse.
  - Coros, unísonos desafinados y conjuntos no se tocan.
  - Es prudente: no se activa en `voz_indian`, `voz_shout`, `voz_ah_zen` ni `voz_wohsah` (correlación 0,3 a −0,5).
- **Puntos de entrada de las notas.** Con la afinación en movimiento, ya no sirven los ciclos enteros. Se buscan por parecido de la cama consigo misma en su origen (≥ 0,8).

| Nº | Variante |
|---|---|
| 13 / 14 | Híbrido + carácter pleno / medio (afinación y titileo al 100 % / 50 %; ruido del cuerpo en los dos) |
| 15 / 16 | B con vida + carácter pleno / medio |
| 17 / 18 / 19 | Híbrido + solo afinación / solo ruido / solo titileo (diagnóstico) |

## Resultados

**Carácter recuperado:**

| Sample | Temblor: real / Híbrido / medio / pleno (cents) | Titileo: real / Híbrido / medio / pleno (dB) |
|---|---|---|
| `voz_ahh_femenina` | 8,8 / 0,1 / 3,7 / 7,4 | 2,5 / 0,2 / 1,0 / 1,4 |
| `trombon_damp` | 2,1 / 1,2 / 1,3 / 2,7 | 0,8 / 0,8 / 0,4 / 0,4 |
| `flauta_vsco_vib` | 9,9 / 6,7 / 7,1 / 8,1 | 1,5 / 0,2 / 0,3 / 0,6 |
| `cello_pizz` | — | 4,2 / 0,3 / 1,3 / 1,5 |

Mediana en las voces de la distancia del titileo al real: 0,87 dB con el Híbrido, 0,42 dB con carácter pleno.

**Parecido de la cama con el sample en el empalme** (coherencia): `voz_ahh`, de 0,61 a 0,86; `voz_whoo`, de 0,48 a 0,73; flauta, de 0,86 a 0,93. Baja en `trombon_damp` (de 0,79 a 0,58) y en `synth_rexxar` (de 0,69 a 0,64).

**Medianas de la batería completa** (17 samples × 7 casos):

| | B suave | Híbrido | Híbrido + medio | Híbrido + pleno | B vida + medio | B vida + pleno |
|---|---|---|---|---|---|---|
| Aspereza en la nota de 30 s, voces | 0,268 | 0,266 | **0,255** | 0,291 | 0,282 | 0,296 |
| Aspereza en la nota de 30 s, instrumentos | 0,152 | 0,176 | 0,164 | 0,152 | 0,164 | 0,143 |
| Repetición | 0,11 | 0,11 | 0,12 | 0,11 | 0,37 | 0,36 |
| Vida (dB) | 0,35 | 0,41 | 0,42 | 0,49 | 0,73 | 0,76 |
| Acorde de 4 (dB) | 0,87 | 0,92 | 1,00 | 1,17 | 1,40 | 1,56 |
| Acorde de 8 (dB) | 2,29 | 1,87 | 2,22 | 2,15 | 2,18 | 2,38 |
| Misma tecla con pedal (dB) | 0,30 | 0,30 | 1,17 | 2,10 | 1,30 | 2,07 |

**Efectos secundarios:**
- **Misma tecla con pedal.** Las notas superpuestas tiemblan cada una a su aire y se baten entre sí, como dos tomas de la misma voz: de 0,3 a 1,2–2,1 dB de fluctuación. No hay anulación, pero sí batido. Hay que oírlo.
- **Flauta más áspera** con carácter (0,175 → 0,22 / 0,27, frente a 0,19 del original): el pleno se pasa.
- **`cello_pizz`.** Mucho menos áspera en la nota larga (0,27 → 0,08), pero algo más inestable en los acordes.
- **Medidas de «estabilidad»** (afinación y nivel de los armónicos): suben por diseño. Ahora la nota se mueve como el original.
- **El «hueco» del empalme** sale algo peor (de −2,0 a −2,8 / −3,1 dB), pero esa medida busca bajadas de nivel, y el titileo las crea a propósito. No es comparable entre versiones con y sin titileo.
- **Carga:** +0,7 a +1,2 s por sample; en los bajos, unos 2 s por la búsqueda de puntos de entrada (en dos pasadas, gruesa y fina). Memoria igual que en la ronda 2 (~67 MB por sample).

## Valoración (medida; pendiente de la escucha)

- **Verificado:**
  - el carácter vuelve donde el detector lo aplica;
  - la cama se parece más al sample en el empalme en las voces con microafinación;
  - las camas de la ronda 2 eran más lisas que el sonido real.
- **Candidato:** **Híbrido + carácter medio (14).** Es la menos áspera en las voces, mantiene la falta de bucle y la estabilidad del Híbrido en los acordes, y recupera la mitad del temblor y del titileo. El pleno (13) se acerca más al original, pero se pasa en la flauta y bate más en la misma tecla repetida.
- **Por comprobar de oído:**
  - si el salto deja de notarse;
  - si el temblor suena a la voz o a un efecto;
  - si el batido en la misma tecla molesta;
  - las voces en las que el detector no actúa.
- **Propuestas no probadas:**
  - un detector de una sola voz más sensible (para `voz_indian` y `voz_shout`);
  - empalmar más despacio en los sonidos que se mantienen.

**Escucha:** `release/escucha_motorA_ronda3_2026-11-29/` (LEEME.txt; `finalistas/` con las 7 voces y 4 instrumentos).

## Decisión e integración (29-11-2026): BETA 2.0

- **Elección del usuario, de oído:** Híbrido + carácter medio, «mucho mejor que de donde partíamos». Integrado por defecto (`Reconstruct::bedMethod = 14`). Todas las camas anteriores siguen en el código y se recuperan cambiando ese número.
- **Versión:** 2.0.0 (`CMakeLists.txt`; entrada en `DESIGN.md`).
- **Pruebas** (sobre la versión 2.0.0):
  - Tests: sin fallos.
  - RtCheck: 0 reservas de memoria con pluck, cello y voz.
  - HostCheck: OK, también sobre el plugin instalado.
  - Audit: 550/0.
- **Motores B–F:** idénticos bit a bit con la cama antigua y con la nueva (3 samples × 5 motores).
- **Cambio en la auditoría «Variación hace distintas las notas»:**
  - La cama nueva hace que doce notas iguales ya difieran 0,98 dB sin Variación, como un sonido real.
  - Ahora se comprueba lo que Variación añade: 2,41 dB, dentro de 0,3–3,2 dB.
  - Antes se medía el total: 3,39 dB, que superaba el límite.
- **Instalado** el 29-11-2026, sha `9f42c7f7`, en `VST3\Blackpanda\Reanima.vst3`. Copia del anterior (sha `c0dbd1d0`): `backups/instalado_antes_beta2_2026-11-29`.
- Sin commit ni compilación para Mac (no pedidos).
