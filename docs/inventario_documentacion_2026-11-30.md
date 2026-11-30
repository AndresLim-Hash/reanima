# Inventario de documentación y ayuda (30-11-2026)

Revisión integral del sistema de ayuda de Reanima 2.1 y creación de los dos manuales. Rama `beta-master-valvula`,
**sin commit y sin instalar**. El motor A no se ha tocado.

Entregables:

- `docs/manual/Reanima — Guía rápida.pdf` (15 páginas) y `docs/manual/Reanima — Guía completa.pdf` (65 páginas).
- Fuentes editables en `docs/manual/` (HTML, CSS, diagramas SVG, capturas, scripts). Cómo se mantienen: `docs/manual/LEEME.md`.
- `docs/manual/ayuda_integrada.md`: inventario generado de todos los textos de ayuda que muestra el plugin.
- La ayuda integrada reescrita en el código (tooltips, bienvenida, guía rápida, guías de pestaña).

---

## 1. Qué se revisó

| Fuente | Contenido | Método |
|---|---|---|
| `Source/HelpText.cpp` | Tooltips de los 213 parámetros, 16 efectos y sus mandos | Cada texto contra `Params.cpp` (nombres, rangos, valores de serie), `PluginEditor.cpp` (qué motor muestra o atenúa cada control: `onlyFor`, `dimUnless`) y `SynthEngine.cpp` (qué lee de verdad el DSP). |
| `setTooltip` en `Source/*.cpp` | Unos 50 tooltips de botones, dibujos y medidores | Lectura y contraste con su comportamiento. |
| `Source/PluginEditor.cpp` | Bienvenida (14 pasos) y Guía rápida (12 pasos) | Solapamiento entre ellas y con los tooltips. |
| `Source/TabGuides.cpp` | 6 guías de pestaña, 3 niveles | Que cada paso señale un control que existe y diga algo cierto. |
| `docs/*.md`, `release/plantilla_windows/LEEME.md`, memoria del proyecto | Decisiones de diseño y mediciones | Como fuente de datos medidos (latencia, nivel, Tonos, CPU de F…). |
| La interfaz real | Las 6 pestañas, los 6 motores, LOOP/Slice, MASTER, calibrado, guías | Capturas nuevas con `ReanimaSnapshot … manual`. |

## 2. Hallazgos

### Errores de contenido (corregidos)

| Dónde | Qué decía | Qué es verdad |
|---|---|---|
| Tooltip de Volumen y paso «Volumen» de la guía de SAMPLE | En SALIDA, de 0 a +6 dB «saturación suave»; «la expresión también lo baja» | Desde el 24-11 no hay saturación: el 0 dB del medidor sale a -4 dBFS y por encima actúa el limitador de MASTER. La expresión es una etapa aparte, antes de los FX. |
| Tooltips de Grano, Spray y Deriva | «Motores B, D y E.» seguido de « Sólo motores B y D.» (dos frases que se contradicen) | B, D y E; en B y D, Spray y Deriva sólo con Modo sustain Granular. |
| Tooltips de Stretch y Aplanar | «Sólo motores B, C y D», pero la ventana sólo los enseñaba en B y D | Actúan en B, C y D: ahora se ven también en C. |
| Tooltip de la fuente de la MATRIZ | No incluía la fuente Expresión | Añadida. |
| Tooltips de Fin, fundidos y Bucle | No decían que sólo actúan con el motor A | Añadido («Motor A»; «Motor A, con Bucle On»). |
| Guía rápida integrada | «12 pasos» con solapes con la Bienvenida | Rehecha: 11 pasos, cada uno con acción y resultado. |
| Guía de SAMPLE | Sin pasos para los motores E y F | Añadidos (nube de granos, Drone Maker). |
| Guía de FX | No mencionaba MASTER (válvula y limitador) | Dos pasos nuevos. |
| Guías de FILTRO · MOD y MATRIZ | No enseñaban a arrastrar una fuente sobre un mando ni el clic derecho | Añadido. |
| Guía de ARP · SEQ | Sin «Ajustar a la escala» | Añadido. |
| `release/plantilla_windows/LEEME.md` | «nuevo selector CC de expresión» | No existía en la ventana (ver abajo). **No editado**: es la plantilla del instalador de la 2.1.0 ya publicada. |

### Errores de funcionamiento encontrados al auditar (corregidos con tu permiso)

1. **«CC de expresión» no tenía control en la ventana**: sólo existía como parámetro del DAW. Ahora es un menú en el panel
   EXPRESIÓN MIDI (`PluginEditor.cpp`).
2. **CC de expresión en CC1 o CC2 no funcionaba**: `SynthEngine` atendía antes la rueda de modulación (CC1) y el soplo (CC2), y
   la expresión nunca se movía. Ahora el CC elegido se atiende primero: con CC1 la rueda pasa a ser la expresión (deja el
   vibrato y la fuente Mod Wheel); con CC2, el soplo. Prueba nueva en `ReanimaAudit a18`: CC1 y CC2 bajan el nivel como el pedal.
3. **Stretch y Aplanar ocultos en el motor C**, aunque el DSP los usa: ahora se muestran en B, C y D.
4. **Transitorio (ms) en el motor D**: no cambia el sonido (medido el 29-11, 0,06 dB de mediana). Por tu decisión, ahora sólo se
   muestra en C. Gan. trans. sigue en C y D.
5. **Etiqueta de la zona del motor F en la forma de onda**: se veía «DRONE Â· x8» (cadena sin UTF-8 en `WaveformView.cpp`).
   Corregido a «DRONE · x8» / «DRONE · CONGELADO».

### Observaciones que no se han cambiado

- En el motor E, el botón **Coherente** se ve cortado («Coher...») a tamaño 100 %: lo muestran las capturas. Es de maquetación
  de la interfaz; queda para otra tarea.
- **Prueba intermitente** de `ReanimaSnapshot`: «Deshacer recupera el sonido de antes del dado» falla a veces con «no había
  paso». Según la sesión del explorador (30-11), no es un fallo de la prueba: el botón Deshacer real se ignora mientras corre el
  análisis que lanza el propio dado. Se reproduce unas 8 veces de cada 60 con `ReanimaAudit dado`. Según la misma sesión, ya está
  corregido en `PluginProcessor` (0 fallos en 120 rondas), compilado y sin instalar; ver `docs/informe_explorador_edicion_2026-11-30.md`.
- **Los textos de los mandos de efectos** (Freq 1, Gain 2, Q 1, Bias DC…) siguen en inglés técnico, como en la ventana: cambiar
  las etiquetas visibles queda fuera de una revisión de textos de ayuda.
- **CPU**: las cifras de los manuales son de este equipo de pruebas (Intel Core de 11.ª generación, muestra de ingeniería). No
  se ha medido en macOS.

## 3. Qué se cambió en el código

| Archivo | Cambio |
|---|---|
| `Source/HelpText.cpp` | Reescrito: tooltips más cortos, nombres tal como se ven en pantalla, disponibilidad en una línea final con la misma fórmula siempre («Motores B y D, con Sustain Sostenido.»), datos corregidos. Se quita el sufijo automático por motor (causaba la contradicción de Grano/Spray/Deriva). |
| `Source/TabGuides.cpp` | Las 6 guías reescritas: concepto breve + Pruébalo + Resultado + Para empezar opcional; 3 niveles; sin repetir los tooltips. Pasos nuevos (E, F, MASTER, válvula, arrastrar fuentes, clic derecho, Ajustar a la escala, ARRASTRAR MIDI…). |
| `Source/Guide.h/.cpp` | Campo `expect` («Resultado») en cada paso, pintado tras «Pruébalo»; `stepAt()` para volcar los textos. |
| `Source/PluginEditor.cpp` | Bienvenida = sólo orientación (12 pasos). Guía rápida = «tu primer sonido» (11 pasos con acción y resultado). Menú «Guía rápida: tu primer sonido». Selector CC de expresión. Stretch/Aplanar en C; Transitorio sólo en C. |
| `Source/SynthEngine.cpp` | El CC de expresión se atiende antes que CC1 y CC2. (Lógica MIDI; ningún cambio de DSP de motores.) |
| `Source/WaveformView.cpp` | UTF-8 en la etiqueta DRONE. |
| `tests/Audit.cpp` | Prueba de CC1 y CC2 como expresión. |
| `tests/UiSnapshot.cpp` | Modo `manual`: capturas a doble resolución, posición de cada panel y botón (`secciones.json`) y volcado de toda la ayuda (`ayuda.json`). |
| `.gitignore` | Restos de la construcción de los manuales. |

## 4. Los manuales

| | Guía rápida | Guía completa |
|---|---|---|
| Páginas | 15 | 65 |
| Estructura | Bienvenida · Primeros pasos · La interfaz · Tu primer sonido · Controles esenciales · Cómo elegir motor · Modificar el sonido · Guardar y recuperar · Consejos · Dónde profundizar | I Básico (8 caps.) · II Intermedio (13) · III Avanzado (9) · Apéndices A-D |
| Capturas reales | 6 | 19 |
| Diagramas (SVG con texto real) | Elegir motor | Elegir motor, envolvente, motores B/D, MATRIZ, flujo de señal, ARP · SEQ |
| Referencia de controles | — | Apéndice A, generado desde los tooltips del plugin al construir |

Control de calidad hecho: todas las páginas renderizadas y revisadas a ojo (textos cortados, solapes, tablas, páginas vacías);
marcadores e índice comprobados (cada entrada lleva a la página de su título y el número impreso coincide); texto seleccionable
y buscable; Segoe UI incrustada; contraste de los colores de texto ≥ 4,5:1; `extraer_ayuda.py` confirma que los manuales sólo
citan controles que existen.

## 5. Pruebas

Compilación Release de `Reanima_VST3`, `Reanima_Standalone` y todas las pruebas, sin errores. Registros en
`research/manual_2026-11-30/`.

| Prueba | Resultado |
|---|---|
| `ReanimaTests` | todo en verde (0 fallos) |
| `ReanimaAudit` | **574 comprobaciones, 0 fallos** (eran 572; las 2 nuevas son CC1 y CC2 como expresión). Incluye «todos los parámetros y efectos tienen ayuda». |
| `ReanimaSnapshot` | **UI OK**, 248 comprobaciones: cada paso de las 6 guías encuentra su control, la burbuja no lo tapa y sigue recibiendo clics; la guía rápida resalta su panel también al 75 %; todos los controles tienen tooltip. |
| `ReanimaRtCheck` (cello, pluck y loop) | todo en verde, sin reservas de memoria en el hilo de audio |
| `ReanimaResizeCheck` | 0 fallos |
| `ReanimaHostCheck` (VST3) | un único fallo: «al reabrir conserva el tamaño» (1025 en vez de 1230). Es el fallo conocido del 29-11: depende del tamaño de la pantalla y la versión instalada falla igual. |

Dato aparte: durante el trabajo, `ReanimaSnapshot` falló 2 veces en «Deshacer recupera el sonido de antes del dado» (ver §2,
observaciones); la ejecución final pasó entera.

