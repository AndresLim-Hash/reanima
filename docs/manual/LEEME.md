# Manuales y ayuda de Reanima: cómo se mantienen

Este directorio contiene las fuentes editables de **Reanima — Guía rápida.pdf** y **Reanima — Guía completa.pdf**, y las
herramientas que los construyen y los comprueban frente al plugin.

## Una sola fuente

Cada texto tiene un dueño. Si cambias un control, cambia el texto en su sitio; lo demás se regenera o se comprueba solo.

| Texto | Dónde se escribe | Cómo llega al resto |
|---|---|---|
| Tooltips de parámetros y efectos | `Source/HelpText.cpp` | El plugin los muestra; el **Apéndice A** de la Guía completa los copia al construirla (`construir.py`, `referencia()`); `ayuda_integrada.md` los lista. |
| Tooltips de botones, dibujos y medidores | junto a cada control (`setTooltip` en `Source/*.cpp`) | `ayuda_integrada.md`, sección 3. |
| Guías de pestaña (Fundamentos, Práctica, Avanzado) | `Source/TabGuides.cpp` | `ayuda_integrada.md`, sección 4. |
| Bienvenida y Guía rápida integrada | `Source/PluginEditor.cpp` (`startWelcome`, `buildGuide`) | `ayuda_integrada.md`, sección 4. |
| Manuales PDF | `guia_rapida.html`, `guia_completa.html`, `estilo.css`, `diagramas/*.svg` | `construir.py`. |
| Capturas | `ReanimaSnapshot <carpeta> manual` (`tests/UiSnapshot.cpp`, `shootManual`) | `capturas/*.png` y `capturas/secciones.json`. |

Papeles, para que no se repitan:

- **Tooltip:** qué hace un control, qué cambia en el sonido y, si sólo actúa en algunos motores o modos, una última línea
  que lo dice («Motores B y D, con Sustain Sostenido.»). Dos o tres frases.
- **Bienvenida:** dónde está cada cosa. Nada más.
- **Guía rápida integrada:** el primer sonido haciendo: cada paso con *Pruébalo* y *Resultado*.
- **Guía de pestaña:** para qué sirve cada panel, con una acción y su resultado; no repite el tooltip.
- **Guía rápida PDF:** el camino corto, visual. **Guía completa PDF:** todo, en tres niveles, más la referencia.

## Qué contenido depende de qué función

| Si cambia… | Revisa |
|---|---|
| Qué motores muestran un control (`onlyFor`, `dimUnless` en `PluginEditor.cpp`) | su tooltip (línea final), la tabla «Qué mandos enseña cada motor» (Guía completa, cap. 5) y «Mandos que dependen de otros» (Guía rápida, cap. 5). |
| Rangos o valores de serie (`Source/Params.cpp`) | tooltips con cifras (Voces 1-16, Transponer ±48, Techo -1 dBTP…), Guía completa caps. 15, 20 y 23. |
| La cadena de señal (`SynthEngine::Voice::render`, `renderNextBlock`, `PluginProcessor::processBlock`) | `diagramas/flujo_senal.svg` y cap. 22. |
| Fuentes o destinos de la MATRIZ y su alcance (`Params.cpp`, `SynthEngine.cpp`) | `diagramas/matriz.svg`, `matrixHelp` en `HelpText.cpp`, cap. 19. |
| ARP · SEQ o la tonalidad (`StepSeq.*`, `KeyDetect.*`) | `diagramas/arp_seq.svg`, cap. 25, guía de ARP · SEQ. |
| MASTER (`MasterStage.h`) o la latencia | cap. 20 y 29 (tabla de latencia de `docs/master_valvula_limitador_2026-11-24.md`). |
| Rendimiento | cap. 29 y la tabla de motores de la Guía rápida: vuelve a medir con `ReanimaCpuBench suite` (ver abajo). |
| MIDI (`SynthEngine::handleMidi…`: CC64, CC66, expresión, MPE) | cap. 26 y el tooltip de `ExprCC`. |
| Etiquetas de la ventana | `nombres_en_pantalla.txt` si un manual cita una etiqueta que no es nombre de parámetro. |

## Construir

```
# 1. Capturas y textos del plugin (tras compilar ReanimaSnapshot). El cello es de VSCO 2 CE (CC0).
build/ReanimaSnapshot_artefacts/Release/ReanimaSnapshot.exe docs/manual/capturas manual "samples_referencia/vsco2ce/Strings/Cello Section/susvib/susvib_A2_v3_1.wav"

# 2. Inventario de la ayuda y comprobación de los nombres citados en los manuales (sale con 1 si alguno no existe)
python docs/manual/extraer_ayuda.py docs/manual/capturas

# 3. Los dos PDF (Chrome + PyMuPDF + Pillow); --revisar deja una imagen de cada página en _construido/paginas
python docs/manual/construir.py --revisar
```

El capítulo de CPU usa `ReanimaCpuBench suite <csv> 64 48000 012345 <cello>` con `SUITE_CONFIGS=0` (datos del 30-11-2026 en
`research/manual_2026-11-30/`).

`construir.py` también comprueba: contraste de los colores de texto (4,5:1 o más), enlaces internos, páginas casi vacías,
texto buscable y Segoe UI incrustada. Los números del índice salen de una primera impresión (dos pasadas).

## Identidad visual

`estilo.css` usa la paleta de `Source/Look.h` y `docs/colores_modulos.md`: portada y separadores con el fondo del plugin
(#0c0e12), páginas interiores claras con los acentos de cada módulo como filetes y su versión oscura para texto. Niveles:
Básico verde, Intermedio azul, Avanzado naranja (los de las guías integradas). Tipografía: Segoe UI, la del plugin.
