# ♥ FAVS con límite real de 20 y gráficos que siguen al DSP (29-11-2026)

Rama `beta-master-valvula`, encima de la cama del motor A (2.0.0 BETA 2.0), que se guarda en su propio commit (`551ea7f`) y no se ha tocado.
**Instalado el 29-11-2026, sha `d6717172`**, en `VST3\Blackpanda\Reanima.vst3`; ReanimaHostCheck sobre la copia instalada: VST3 OK.
Copia del anterior (sha `9f42c7f7`): `backups/instalado_antes_favs_graficos_2026-11-29`. Resultados de las pruebas en `research/favs_graficos_2026-11-29/`.

## Resumen para el usuario

- **♥ FAVS guarda como máximo 20 presets**, ordenados por usos (en empate, primero el último usado). Hay otros 20 presets como máximo «en camino» a FAVS. En total son **40 registros como máximo**, y no se guarda nada más.
- **Un uso cuenta cuando el preset sigue cargado al menos 20 s y tocas una nota nueva con él.** Hojear con ◀ ▶ ya no cuenta. Lo decidiste tras ver la prueba: con el conteo de antes, ningún preset que usabas de verdad llegaba a FAVS.
- Si **renombras un preset tuyo en el Explorador**, conserva sus usos y su sitio. Si lo **borras**, sale de la lista.
- **Gráficos en vivo** en:
  - LFO 1, 2 y 3, ENV 2 y la envolvente de pitch (EDICIÓN);
  - la envolvente de amplitud, con un punto sobre la curva naranja de SAMPLE;
  - una tira nueva en EXPRESIÓN MIDI (bend, rueda, presión y vibrato);
  - una barra bajo la cantidad de cada fila de la MATRIZ (la profundidad que aplica ahora).

  Todos muestran la fase y el valor reales del DSP en la última nota, igual que los anillos de los knobs.
- **El sonido no cambia**: el audio es idéntico bit a bit con los gráficos en marcha y sin ellos. Audit sigue en 550/0.
- **Falta tu vista y tu oído en Ableton.** Ya está instalado: hay que volver a abrir Reanima (o reiniciar Live) para que cargue la versión nueva.

## 1. ♥ FAVS (lo que pediste y cómo quedó)

| Decisión tuya | Cómo funciona |
|---|---|
| Limitar ♥ FAVS (no una lista nueva) | Como máximo 20 favoritos y 20 candidatos, en una sola clave `presetUsage` de `Reanima.settings`. |
| Sale el de menos usos | Cuando falta sitio entre los candidatos, sale el que tiene menos usos; si empatan, el que lleva más tiempo sin usarse. |
| Entra al 5.º uso | Igual que antes. Con FAVS lleno, un automático entra **solo si tiene más usos** que el automático más débil, y ese vuelve a candidatos con sus usos. Un empate no entra, para que dos presets no se vayan echando el uno al otro. |
| Los corazones a mano no salen solos | Si los 20 son corazones a mano, el 21.º se rechaza con el aviso «FAVS lleno». Si hay automáticos, sale el más débil. |
| Quitados a mano | Siguen sin volver solos. |
| Renombrados | Se reconocen por una huella del archivo (los bytes y el tamaño). Se comprueba al abrir la lista. |
| Uso = 20 s cargado + notas | Hojear, dejarlo en silencio o que siga sonando la cola de la nota anterior no cuenta. |

- **Versiones anteriores:** las listas sin límite (`favourites`, `favouritesDismissed` y un `uses_…` por preset) se pasan al formato nuevo una sola vez y después se borran.
  - Un favorito antiguo con menos de 5 usos se trata como marcado a mano.
  - Los contadores de presets que no eran favoritos se pierden: solo se guardaba un número sin el nombre del preset, y no se puede saber a cuál pertenecen.
- **La biblioteca no cambia:** ni los presets de fábrica ni la carpeta de presets tuyos (comprobado comparando la huella antes y después).
- **Límite que hay que conocer (medido):**
  - Si vuelves a **más de 20 presets por turnos**, el límite de 20 candidatos hace que se expulsen entre sí antes de llegar a 5 usos. Con 25 presets usados por turnos, llegan a FAVS 11 de los 19 que tenían 5 usos o más.
  - Con 18 presets que usas mientras hojeas otros 160, llegan **los 14 de 14** que pasan de 5 usos.
  - Con 60 presets en rotación estricta no llega ninguno.
  - Es el precio de un límite real de 40 registros. Si molesta en la práctica, la opción es tener más candidatos.

## 2. Gráficos en vivo

**Arquitectura**
- El hilo de audio escribe una vez por bloque una foto de la nota más nueva en `LiveTelemetry` (`Source/LiveTelemetry.h`):
  - la fase, el valor y la velocidad de los 3 LFO;
  - el nivel y la etapa de ENV 2;
  - la envolvente de amplitud y la de pitch;
  - bend, rueda, presión y vibrato;
  - lo que suma cada fila de la matriz.

  Usa un *seqlock* sobre atómicos: sin locks, sin reservas de memoria y sin dibujar en el audio. Cuesta unos 16 ns por bloque.
- La interfaz lee esa foto una vez por fotograma de pantalla (`VBlankAttachment`, como máximo unas 60 veces por segundo; el temporizador de 30 Hz hace de respaldo).
- `LiveClock` (`Source/LiveView.h`) hace avanzar la fase a su velocidad real entre bloque y bloque y se corrige suavemente hacia lo que dice el audio. Así el movimiento no depende del tamaño de bloque.
- Si el audio deja de escribir durante 200 ms (transporte parado o bypass), el gráfico se queda quieto.
- Solo se actualizan los gráficos de la pestaña visible.

**Qué muestra cada panel**
- **LFO**
  - Un punto con una estela sobre dos ciclos de la onda tal como la hacen las voces. La longitud de la estela indica la velocidad; a velocidades altas se ilumina toda la onda.
  - Sin notas, el punto aparece atenuado en la fase libre, que es la que toma una nota sin Retrig.
  - Con Deriva, S&H o Suavidad > 0, la estela dibuja los valores que el LFO toma de verdad.
  - **Corrección incluida:** el dibujo del Triángulo estaba desplazado un cuarto de ciclo respecto al DSP. Ahora sale de la misma función que usan las voces: empieza abajo, como suena.
- **ENV 2:** la curva usa las exponenciales reales del DSP en lugar de una aproximación. El punto sigue la etapa y el nivel reales.
- **Envolvente de pitch** y **amplitud** (curva naranja de SAMPLE): el punto avanza con el tiempo de la nota y su altura es el nivel real. En la amplitud, al soltar la tecla el punto salta al tramo de release dibujado.
- **Expresión MIDI:** cuatro medidores con texto de 10 px. El de vibrato muestra su alcance actual y dónde está dentro de él.
- **Matriz:** una barra sobre la escala del propio deslizador: de 0 a «fuente × cantidad» de este momento.

**CPU (interfaz):** en FILTRO · MOD, con los 5 gráficos moviéndose y repintándose enteros, cada fotograma cuesta 1,37 ms de media y 3,3 ms en el peor caso. A 60 fps es un 8 % de un núcleo del hilo de la interfaz.
- La parte fija de cada gráfico se guarda como imagen.
- Los textos de Expresión solo se redibujan cuando cambia su valor: en JUCE 8, dibujar un texto cuesta unos 0,4 ms.

## 3. Pruebas

| Prueba | Resultado |
|---|---|
| ReanimaTests | ALL PASSED (0 failures) |
| ReanimaAudit | 550 comprobaciones, 0 fallos |
| ReanimaRtCheck (los 3 samples de la última vez) | ALL PASSED: 0 reservas de memoria (817 comprobaciones) |
| ReanimaHostCheck `build/…/Reanima.vst3` | VST3 OK |
| ReanimaResizeCheck | 0 fallos |
| ReanimaSnapshot | UI OK, 244 comprobaciones (22 nuevas) |

**Pruebas nuevas** (`tests/UiLiveChecks.h`; `ReanimaSnapshot <carpeta> vivo` lanza solo estas):

- **FAVS:**
  - nunca pasa de 20 + 20 registros, sin duplicados;
  - orden por usos y desempate;
  - corazón n.º 21 rechazado;
  - entra el corazón y sale el automático más débil;
  - el empate no entra;
  - lo quitado a mano no vuelve;
  - se conserva al reabrir el archivo;
  - renombrado y borrado;
  - paso desde versiones anteriores;
  - hojear o dejar en silencio no cuenta y tocar sí;
  - la biblioteca no cambia.
- **Telemetría:**
  - la fase del LFO coincide con la de la voz con bloques de 37 a 2048 muestras, a 0,05, 2 y 29 Hz (error 0);
  - fila de la matriz = fuente × cantidad;
  - la velocidad dibujada sigue la automatización y la modulación (×4 exacto);
  - bend, rueda y presión llegan tal como los usa la nota.
- **Reloj a 60 fps** con bloques de 64 a 4096 y retrasos del audio de hasta 1 ms: irregularidad por debajo del 1 % y desfase máximo de 2,7° a 8 Hz.
- **Dibujos:**
  - el punto está sobre la onda real en las 7 formas;
  - en silencio, LFO atenuado y sin punto en la envolvente;
  - ENV 2 avanza sin retroceder;
  - Expresión, Matriz, pitch y amplitud muestran su punto.
- **CPU:** la medida de arriba.
- **Sin interferencias:** el audio con el editor abierto y fotogramas entre bloques es idéntico bit a bit al audio sin editor.

**Dos pruebas antiguas fallaron por el camino:**
- **«Abrir y cerrar las guías no carga ni cambia el sample».** Ninguna guía carga nada: el análisis ampliado en segundo plano (modelos B, C y D) terminaba durante la prueba y sustituía el objeto del sample. He corregido la prueba para que espere a ese análisis.
  - *Hipótesis no comprobada:* ese análisis tarda ahora más por la cama nueva del motor A.
- **«Deshacer recupera el sonido de antes del dado».** Falló 2 de 6 veces y pasó en las demás, incluida la final: es intermitente. No lo he tocado.

## 4. Archivos

- **Nuevos:**
  - `Source/LiveTelemetry.h`
  - `Source/LiveView.h`
  - `Source/PresetUsage.h` y `.cpp`
  - `tests/UiLiveChecks.h`
- **Modificados:**
  - `Source/SynthEngine.h` y `.cpp`: solo escriben la telemetría y no cambian el sonido;
  - `Source/PluginEditor.h` y `.cpp`, `Source/Displays.h` y `.cpp`, `Source/EditPage.h` y `.cpp`, `Source/WaveformView.h` y `.cpp`;
  - `CMakeLists.txt`: `PresetUsage.cpp` en cada objetivo;
  - `tests/UiSnapshot.cpp`.
- `SynthEngine.cpp` y `CMakeLists.txt` también tenían cambios del motor A. Se han separado: el motor A va en el commit `551ea7f` y esto en el siguiente. La versión intermedia (solo el motor A) no se ha compilado por separado; la final sí.

## 5. Pendiente

- Tu vista en Ableton: si el punto y la estela se leen bien, si la tira de Expresión cabe a tu escala y si te molesta el triángulo corregido.
- Instalación y commits hechos a petición tuya (29-11-2026).
