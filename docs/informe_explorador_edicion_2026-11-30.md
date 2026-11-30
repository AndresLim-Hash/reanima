# Explorador con catálogo, icono de calibración y EDICIÓN/LOOP — 30-11-2026

Estado: hecho, probado y **instalado** (sha 4e3e0009, con el arreglo del dado, copia anterior en `backups/instalado_antes_explorador_edicion_2026-11-30`).
**Sin commit.** Probado en Ableton Live 12 con control de pantalla (ver «Prueba en Live»); la escucha de oído queda para el usuario.

## Decisiones del usuario

- LOOP: INICIO/FINAL = la Ventana, solo en sus longitudes (sin parámetro nuevo). El Cruce funde la costura (30 ms, se queda).
- FIN, fundidos y BUCLE: también en B, C y D; en E y F se atenúan con explicación. Motor A sin tocar.
- Etiquetas a media altura, FIN → FINAL; agarre del más cercano, empate por dirección.
- Calibrado del teclado: fuera de la barra, en el menú «?».
- Explorador: pasada ligera y luego análisis de 30 s; instrumento por nombre + carpeta + coherencia; solo con el explorador
  abierto; tres columnas; Live/Splice se catalogan solos; duplicados y movidos por huella del audio.

## 3. EDICIÓN / LOOP

**Problema reproducido** (prueba `ReanimaAudit edicion`): en LOOP el parámetro Inicio no cambia nada de lo que suena
(diferencia 0 tras los 2 ms de fundido de entrada). **Causa:** de arquitectura. El modo LOOP (`SynthEngine::renderLoop`) lee
el loop entero o su Ventana (`LoopWinLen`/`LoopWinPos`) y nunca leía `StartPos`, `EndPos`, los fundidos ni el BUCLE. La página
EDICIÓN los dibujaba y dejaba arrastrar igual. No era un fallo de coordenadas: la conversión onda→muestra era correcta. Además,
fuera de LOOP, FIN, los fundidos y el BUCLE solo actuaban en el motor A (`renderRebuild`); B, C y D solo leían INICIO.

**Solución:**
- `EditPage.*`: modo LOOP. INICIO y FINAL son los bordes de la Ventana. Al arrastrar, el borde va al ratón (a semicorcheas;
  con Alt, libre) y se elige la longitud que deja el otro borde más cerca. El asa verde antes de FINAL es el Cruce. En SLICE
  las líneas se atenúan y no se pueden agarrar; en E y F se atenúan, con tooltip. Etiquetas a media altura, hacia dentro y con
  borde. Agarre del más cercano; si dos coinciden, la dirección decide. Límites: INICIO < FINAL (≥ 5 ms), el bucle dentro y
  de ≥ 5 ms, los fundidos juntos ≤ la región. Gestos de automatización en los parámetros que se mueven de verdad.
- `SynthEngine`: `loopSeam` + `readSeamed`. La costura de la Ventana se funde (potencia constante) con el audio que sigue en el
  archivo: antes de FINAL con lo anterior a INICIO o, si no hay sitio, tras INICIO con lo que sigue a FINAL. Se aplica en todas
  las lecturas (plana, Bungee, Signalsmith, Beats); el loop entero no cambia. `EditPlan` lleva FIN, fundidos y BUCLE a B, C y
  D: la ganancia va por la posición en el original, con un paso suavizado en 3 ms. En B y D el BUCLE sustituye a la fuente de
  sostenido; con Sostenido, la fuente entra antes de FINAL. Sin asignaciones de memoria.
- `WaveformView`: ya no dibuja INICIO en LOOP (no hacía nada).
- Ayuda: tooltips de Final, fundidos, Bucle, Cruce y Ventana; guía de EDICIÓN; el parámetro se llama «Final» (mismo ID).

**Pruebas** (`ReanimaAudit edicion`: 34 de 34; `ReanimaSnapshot <dir> edicion <loop>`: 3 de 3):
- Arrastrar INICIO y FINAL en la vista de EDICIÓN → parámetros → `processBlock`: suena el archivo desde INICIO (parecido 0,985),
  y en la 2.ª vuelta vuelve a INICIO (0,985).
- Ventana del tiempo 2 al 3: suena desde su primera muestra (parecido 1,0000) y solo esos tonos.
- Costura: sin Cruce, esquina ×9 sobre la del propio sonido (clic); con 30 ms, ×1,1. Beats, Complex y Complex Pro a 120 y
  100 BPM: la costura no añade clics.
- Mover INICIO/FINAL 5 veces mientras suena: sin clics (×1,9).
- B, C y D: FINAL corta (−240 dB después, sin clic); el fundido de entrada sube (−23 dB en 4 ms); el BUCLE mantiene la nota a
  2,5 s (±0 dB, sin clics); mover FINAL por detrás de la nota la apaga sin clic; con las líneas en su sitio suena igual,
  muestra a muestra. A: fundido y bucle iguales que antes.
- Audio real (Drum loop 100 bpm, Pluck A3, Cello A2): la Ventana cambia lo que suena y moverla no hace clic; FINAL y los
  fundidos en B, C y D, sin clics.
- Las 8 pruebas antiguas de la Ventana se miden ahora con Cruce 0 (comprueban qué parte se lee; el Cruce tiene sus propias pruebas).

## 2. Icono de calibración

Toda la ventana se escala con una sola transformación, así que la geometría es la misma de 60 a 200 %. El icono pasa a
**? → Calibrar teclado MIDI...** (con marca cuando está abierto). La barra queda: pestañas | A B = nivel | Deshacer Rehacer ?.
Están actualizados el tooltip de «?», el recorrido de bienvenida y las pruebas (`showCalibration`/`calibrationShown`).

## 1. Explorador con catálogo

`Source/SampleLibrary.*` (nuevo) y `Source/SampleBrowser.*` (rehecho).
- Un hilo de baja prioridad, compartido por todas las ventanas del proceso, que solo trabaja con un explorador abierto.
- Primero una pasada ligera: cabecera, metadatos ACID/smpl, nombre y carpetas, huella. Después, el análisis de los primeros
  30 s leídos por trozos: nota (YIN), tonalidad (`KeyDetect`, fiabilidad medida), loop/BPM/percusivo (`analyseLoop`, solo si se
  lee el archivo entero), duración audible y número de clases de altura.
- Cada campo guarda de dónde sale (metadatos > nombre > carpeta > análisis > estimado) y su confianza; si no es fiable queda
  «desconocido».
- La caché se guarda por biblioteca en `Blackpanda/Reanima/Catalogo`, se lee y se escribe fuera del hilo de interfaz y fuera
  del candado.
- Al reabrir detecta archivos nuevos, cambiados, borrados y movidos o renombrados (estos conservan su análisis). Marca los
  duplicados. Ignora los `._` de macOS. Los archivos no se tocan nunca.
- Interfaz en tres columnas:
  - Bibliotecas con su estado (clic derecho: reescanear, ver errores, quitar).
  - Tabla ordenable: nombre, instrumento, tipo, nota/tono, BPM, duración y lugar. La carpeta se navega como antes; con
    filtros, busca en la carpeta, su biblioteca o todas.
  - Filtros combinables (instrumentos y tipos, varios a la vez; nota/acorde; tonalidad y modo; BPM con ½×/2×; tonal o
    percusivo; solo duplicados) y la ficha del archivo con el origen de cada dato.
- Se conserva lo de antes: fuentes de Live/Splice, favoritas, Recientes de Splice, escuchar, cargar el último.

**Pruebas:**
- `ReanimaAudit catalogo`: 14 de 14. Una biblioteca con y sin metadatos, un duplicado y un roto; filtros; caché; cambios
  (1 nuevo, 1 cambiado, 1 borrado, 1 movido); 300 archivos; pausa al cerrar.
- Prueba de estrés (abrir y cerrar 30 veces con audio sonando): el hilo de interfaz se para como mucho **13,6 ms**. Con la
  primera versión llegaba a 3,8 s; las causas eran la caché leída en el hilo de interfaz, guardar bajo el candado y buscar fila
  por fila. Corregido.

**Rendimiento real** (`ReanimaAudit biblioteca "samples_prueba/all samples"`, 7369 archivos, solo lectura):
- Pasada ligera: 59 s (ya se puede buscar). Análisis completo: 18 min en segundo plano (146 ms por archivo; los stems largos
  pesan más).
- Reabrir: 1,6 s de caché y 5,4 s para comprobar las carpetas.
- Origen de cada campo:

  | Campo | nombre | metadatos | análisis | estimado | desconocido |
  |---|---|---|---|---|---|
  | Instrumento | 6119 | 0 | 0 | 188 | 1062 |
  | Tipo | 3492 | 357 | 541 | 1791 | 1188 |
  | BPM | 2806 | 240 | 554 | 0 | 3769 |
  | Tonalidad | 3451 | 0 | 72 | 0 | 3846 |
  | Nota | 825 | 46 | 2469 | 0 | 4029 |

- 79 con error (78 eran `._` de macOS, que ahora se ignoran) y 47 duplicados.

## Regresiones

| Prueba | Resultado |
|---|---|
| `ReanimaAudit fast` | 622 comprobaciones; los únicos fallos eran los 8 de la Ventana (ahora con Cruce 0) y el de la caché asíncrona: corregidos y repasados por separado |
| `ReanimaSnapshot` | 250 de 250 |
| `ReanimaTests` | todo correcto |
| `ReanimaRtCheck` | 0 asignaciones en el hilo de audio |
| `ReanimaResizeCheck` | OK |
| `ReanimaHostCheck` | solo el fallo conocido «al reabrir conserva el tamaño» |

El banco de calidad (`regresion.py`) no se pasó: sus líneas base son anteriores a cambios ya aprobados. La identidad del sonido
por defecto se comprueba muestra a muestra en `edicion`.

## Manuales

- Textos de `guia_completa.html` y `guia_rapida.html` actualizados.
- Capturas regeneradas, `extraer_ayuda.py` sin nombres desconocidos, y los dos PDF reconstruidos sin avisos.

## Prueba en Live (30-11-2026, tarde)

Reanima cargado en una pista MIDI de un set nuevo (cerrado sin guardar y vuelto a abrir para instalar cada corrección).
- Barra de pestañas sin el icono; la ventana carga bien.
- Explorador: abre en el acto. En un arranque limpio, el catálogo sale de la caché (10 670 archivos, con instrumento, tipo y
  BPM). Busca «kick» en todas las bibliotecas (713 resultados) y carga un loop de Splice con doble clic.
- La primera vez que se abrió en Live, la caché no se cargó y se reanalizó todo. No se repitió en las tres aperturas
  siguientes (todas al instante). No he dado con la causa; queda vigilado.
- EDICIÓN/LOOP: se arrastra INICIO cogiéndolo por su etiqueta; la Ventana pasa a 1 compás desde los 2 s y FINAL se queda en
  4 s. La nota suena (medidores de SALIDA y de la pista).
- Fallos que Live destapó y que ya están corregidos:
  1. Con INICIO en el borde izquierdo, la zona de agarre quedaba fuera de la onda y el arrastre hacía una selección. Ahora
     la etiqueta también se agarra y la zona de agarre sale un poco del borde.
  2. Al arrastrar, FINAL se iba moviendo en cada paso del ratón (acababa en 2,5 s). Ahora el borde contrario se fija al pulsar;
     hay una prueba que arrastra en 12 pasos.
  3. En LOOP, los mandos Final y fundidos y los del BUCLE parecían activos sin actuar. Ahora se atenúan en LOOP y en E y F;
     Cruce sigue activo en LOOP cuando hay Ventana.
- Al buscar el botón de la ventana del plugin, Live abrió su diálogo de «guardar preset». Lo cancelé y no quedó ningún archivo.

## Pendiente

- Escucha de oído en Live (Live queda abierto con el set de prueba, sin guardar).
- macOS: sin compilar.
- La vista previa del explorador sigue decodificando 15 s en el hilo de mensajes al seleccionar una fila (problema anterior).
- En LOOP, el fundido de entrada (FadeIn) no tiene equivalente; solo el Cruce.
- La tonalidad por análisis solo se acepta con fiabilidad ≥ 0,6; por eso hay pocas.
- El análisis de 7000+ archivos tarda unos 18 min con el explorador abierto.

## Fallo intermitente «Deshacer recupera el sonido de antes del dado» (resuelto)

**Causa:** al cargar un sample se analiza solo para el motor A. Si el dado cae en un motor que necesita el análisis completo
(B, C, D, o cualquiera con Reverse), se lanza ese análisis al atender el hilo de mensajes. Mientras dura, `undo()` y `redo()`
no hacían nada y no avisaban; el botón seguía encendido, porque `canUndo` solo mira el historial. El dado se siembra con el
reloj, así que solo fallaba cuando la tirada caía en esos motores.

**Comprobación:** el modo `ReanimaAudit dado <sample>` repite los pasos de la prueba 60 veces. Antes: 8 de 60 deshacer
rechazados, los 8 con ese análisis en marcha.

**Arreglo:** `PluginProcessor.cpp`, `startLoad`, `undo` y `redo`. Deshacer y Rehacer ya no esperan cuando la carga en curso es
solo ese análisis extra, que al terminar no toca mandos ni historial. Si la carga es un sample nuevo o una edición del audio,
siguen esperando.

**Después:**
- 0 rechazados en 120 rondas (pluck y chelo).
- Valores idénticos a los de antes de la tirada, también cuando el análisis termina después del deshacer.
- `ReanimaTests` sin fallos; `ReanimaSnapshot` 250 de 250.
