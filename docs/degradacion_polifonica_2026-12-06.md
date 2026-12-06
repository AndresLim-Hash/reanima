# Degradación polifónica: búsqueda de la causa (06-12-2026)

Sin instalar ni guardar en git. Datos: `research/degradacion_2026-12-06/`.
Escucha: `release/escucha_degradacion_2026-12-06/` (LEEME.txt).

## Lo que describiste

- Al tocar varias notas, una distorsión sucia continua y pérdida de definición.
- Buffer de 64 a 128 muestras, CPU de Live normal.
- Sin pedal y sin distorsión ni compresor en FX.

## Herramientas nuevas (ReanimaAudit)

**`polifonia <sample>`:** recorre los 260 presets de fábrica. Para cada uno toca acordes de 1, 3 y 6 notas con tus ajustes
reales (volumen −6 dB). Mide:
- cuánto entra al MASTER;
- cuánto baja el limitador;
- el tiempo de cada bloque;
- con `lineal=1`, el acorde frente a la suma de sus notas.

**Opciones nuevas de `estres`:**
- `preset=N`: un preset de fábrica.
- `presetfile=…`: un preset tuyo, tal cual.
- `sola=1`: solo las notas juntas.
- Variables de entorno para probar el limitador (`LIM_LOOK`, `LIM_HOLD`, `LIM_REL`) y para quitar el techo por voz
  (`SIN_TECHO_VOZ`). Por defecto, todo queda como estaba.

## Descartado (medido)

| Sospecha | Resultado |
|---|---|
| La suma de voces, los efectos y el MASTER no son lineales | Con instancias limpias, el acorde = la suma de sus notas a −92 dB (presets 40, 120, 160 con cello) |
| El tamaño de bloque (64/128 de Live) | 64, 128, 1024 y otros dan el mismo sonido bit a bit (15 presets, cello y pluck) |
| 44,1 kHz | Lineal (−96 a −138 dB) en 9 presets |
| Limitador en presets de fábrica | Con 6 notas, solo 3 de 260 presets lo rozan (cello ff) |
| CPU | A 64 muestras y 6 notas, solo «Supersierra gigante» (motor C, unísono 16) se pasa: media 60 %, con bloques por encima del tiempo real. El resto está por debajo del 40 % de media. |

**Falsa alarma aclarada:** al principio, algunos presets parecían sonar distinto según el tamaño de bloque. Era el análisis de
fondo del sample (los parciales del motor C, entre otros), que en la prueba no había terminado cuando sonaba la primera nota.
Con la espera suficiente, todo es idéntico.

## Encontrado con tu preset mARC ONE (motor F)

Hay dos fuentes de suciedad, las dos moderadas.

### 1. El limitador del MASTER

**Cuándo actúa:** un acorde de 6 notas llega a +1 dBFS, unos 2 dB por encima del techo (−1 dBTP).

**Qué hace:** apenas baja el nivel (0,12 dB de media, 1,8 dB como mucho), pero añade unos −35 dB de suciedad; −30 dB en el
peor tramo de 100 ms.

**Ajustes probados:**

| Anticipación | Retención | Recuperación | Suciedad | Peor tramo |
|---|---|---|---|---|
| 1,5 ms (actual) | 0 | 60 ms | −35,1 dB | −29,9 dB |
| 3 ms | 10 ms | 60 ms | −36,7 dB | −31,6 dB |
| 5 ms | 20 ms | 150 ms | −38,8 dB | −33,7 dB |

Mejoran como mucho 4 dB, a costa de 3,5 ms más de latencia. Es lo que cuesta pillar picos de 2 dB: la solución de fondo es
que no lleguen (más margen de volumen).

### 2. El redondeo de picos por voz de los motores E y F

**Qué es:** las fases aleatorias del drone se apilan en picos, y cada voz los redondea desde el 80 % del pico del sample.

**Cuánto ensucia:** en mARC ONE, unos −37 dB; −29,5 dB en el peor tramo. Actúa en cada nota, también sola, así que no es
cosa de la polifonía.

## Falta

- **Tu escucha:** saber si es esto lo que oyes en Live.
  - Si lo es, hay opciones a decidir de oído:
    - más margen por defecto en polifonía;
    - un limitador más lento;
    - un techo por voz más alto en F.
  - Si no lo es, hace falta un ejemplo: lo que se mide fuera de Live está limpio.
- No he cambiado ningún sonido aprobado.

## Tu escucha y el arreglo (06-12, tarde)

**Lo que oíste:**
- En notas sostenidas, 1 («como ahora») y 3 («sin limitador») rompen hacia el segundo 1 y el 3.
- 2 («sin techo por voz») y 4 («sin ninguno») están limpios.

La causa es, por tanto, el **redondeo de picos por voz de E y F**. El limitador no lo es: en tu prueba no se oye.

**Por qué no basta con quitarlo:** medido en la biblioteca de referencia (120 samples × 6 casos × E y F), el volumen
medio no cambia, pero los picos de una voz suben hasta 9 dB (lo normal es 2 o 3 dB).

**El arreglo (sin instalar):** el redondeo, que deformaba la onda muestra a muestra desde el 80 % del pico, se quita en
E y F. En su lugar hay un control suave por voz:
- Solo actúa cuando el pico pasa **6 dB por encima** del pico del sample.
- Entonces baja el volumen de esa voz lo que pide el pico, sin deformar la onda: baja en cerca de 1 ms y se recupera
  en 60 ms.
- No mira por delante: así E y F siguen sonando desde la nota, sin retraso.

**Ajustes probados:**
- **Umbral a 0, 3 y 6 dB sobre el pico del sample:**
  - a 0 dB actuaba tan a menudo que bombearía;
  - a 6 dB solo frena los picos raros.
- **Una versión que miraba 2 ms por delante:** retrasaba 2 ms el principio de las notas de E y F, y el Audit lo rechazó
  («suena desde la nota, sin retardo»).
- **Una bajada instantánea:** añadía unos pocos clics en plucks y 808 con F. Con la bajada de 1 ms vuelven al nivel de
  «sin techo».

| Medida (biblioteca: 120 samples × 6 casos, E y F) | Sin techo | Arreglo |
|---|---|---|
| Subida del pico frente a ahora (p90 / máximo) | +2,8 / +9,4 dB | +2,6 / +7,9 dB |
| Volumen medio (mediana) | igual | igual |
| Clics frente a ahora | 35 menos | 33 menos |
| Casos idénticos a «sin techo» | — | 1279 de 1440 |
| Casos en que actúa | — | 104 de 1440 (sobre todo loops de batería), hasta 4,9 dB |

**En tu mARC ONE no llega a actuar:** el arreglo es idéntico a «sin techo por voz», el que oíste limpio (diferencia
máxima 3·10⁻⁸, el redondeo del archivo).

- **Escucha:** `5_nuevo_control_suave` en `release/escucha_degradacion_2026-12-06/`.
- **Motores A a D:** sin cambios. Su techo solo redondea lo que pasa del pico del sample, como antes.
- **Datos:** `research/techo_voz_2026-12-06/` (resumen.txt).
- **Pruebas:**
  - ReanimaTests: todo bien.
  - RtCheck: todo bien, 865 comprobaciones; ninguna reserva de memoria en el audio.
  - Audit completo: 679 comprobaciones, 0 fallos.
  - Snapshot: 267 comprobaciones, 0 fallos.

**Arreglado de paso en la herramienta de pruebas:** el Audit se caía al llegar a «EDICIÓN: imán» por falta de pila.
- La función principal del Audit ya ocupaba 915 KB de los 1024 KB de la pila.
- Ahora el Audit se enlaza con 16 MB de pila.
- No afecta al plugin: crear una instancia de Reanima cabe en 256 KB.
