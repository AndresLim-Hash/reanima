# REANIMA Link

Dispositivo de Max for Live (efecto MIDI) que lleva la escala de Ableton Live a Reanima.

## Uso

1. Pon **REANIMA Link** en la pista MIDI, delante de Reanima.
2. En Reanima, pestaña **CHD · ARP · SEQ**, enciende **SYNC DAW**.
3. En el transporte de Live, enciende el botón de escala y elige la tónica y la escala.

El cuadro de REANIMA Link muestra la escala que capta (por ejemplo «Fa# pentatónica menor»). Con el modo de escala de Live apagado, muestra «Escala de Live apagada».

En Reanima, la línea de estado de TONALIDAD dice «Live: …». También puede decir:
- «Sin señal de REANIMA Link», si no le llega nada en 2,5 s.
- «Live tiene el modo Escala apagado».

En esos dos casos, Reanima usa la tonalidad de «Tonalidad de».

SYNC DAW se guarda con el proyecto; los presets no lo cambian.

## Instalación

Los instaladores de Reanima (el .exe de Windows y el .pkg del .dmg de Mac) lo instalan solos en tu User Library de
Ableton, en `Presets\MIDI Effects\Max MIDI Effect\`: la que tenga configurada Live o, si no, la de por
defecto (`Documentos\Ableton\User Library` en Windows, `~/Música/Ableton/User Library` en Mac). Para instalarlo a mano, copia ahí
`REANIMA Link.amxd`. En Live aparece en el navegador. Para cargarlo, arrástralo a la pista o haz doble clic con la pista seleccionada.

## Guardarlo con el proyecto

Con REANIMA Link en el proyecto, usa una vez **Archivo → Recopilar todo y guardar** (con «Archivos de la
Librería del usuario» en Sí). Live copia el dispositivo a
`<carpeta del proyecto>\Presets\MIDI Effects\Max MIDI Effect\REANIMA Link.amxd` y desde entonces el proyecto
lo carga desde ahí, aunque se abra en otro ordenador sin el dispositivo en la Biblioteca. Probado en Live 12.4.3 el 08-12-2026.

## Cómo funciona

El dispositivo observa la canción de Live (`root_note`, `scale_mode` y `scale_intervals`). La envía como controladores MIDI por el canal 16, una vez por segundo y en cada cambio. El MIDI que pasa por el dispositivo sigue igual.

| CC  | Valor |
|-----|-------|
| 102 | tónica, 0–11 |
| 103 | modo de escala de Live, 0/1 |
| 104 | notas 0–5 de la escala (bits) |
| 105 | notas 6–11 de la escala (bits) |

Cada valor va precedido de un 127. Así un valor repetido no se pierde: Live entrega los CC al VST3 como cambios de parámetro y descarta los repetidos. Reanima consume estos cuatro CC y no los toca el motor.

## Regenerar

```
python link/make_link.py
```

El script escribe el dispositivo ya congelado, con el logo (`reanima_link_logo*.png`) dentro. Los nombres de las escalas salen de `Source/StepSeq.cpp` (`link/escalas.py`) y de las escalas de Live que Reanima no tiene.
