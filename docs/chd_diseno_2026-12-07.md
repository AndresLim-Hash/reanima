# CHD · ARP · SEQ y REANIMA Link — diseño aprobado (07-12-2026)

## Decisiones del usuario
- Una nota: modo **Tonalidad** (acorde diatónico del grado; los tipos pueden forzar) o **Fijo** (tipo elegido en todas las teclas).
- Fuera de escala (modo Tonalidad): **acorde prestado** (buscar la raíz en modos paralelos de la misma tónica: menor/mayor paralela, dórica, mixolidia, frigia, lidia, menor armónica, melódica; acorde diatónico de ese modo; último recurso, tríada mayor).
- Varias notas: **manda la última** pulsada; al soltarla vuelve la anterior aún pulsada.
- Tipos: Mayor, Menor, Sus2, Sus4, Disminuido. Extensiones combinables: 6, 7, maj7, 9, 11, 13.
- Voicing: dial en cascada (v>0 sube la grave una octava v veces; v<0 baja la aguda) + interruptor **Conducción suave** (inversión más cercana al acorde anterior).
- Bajo elegible: Off / Fundamental / Quinta / Inversión, 1 o 2 octavas por debajo.
- Rasgueo (ms, arriba/abajo) + Humanizar (tiempo y velocidad).
- Orden con ARP · SEQ: por defecto CHD → ARP; interruptor **Acordes por paso** (ARP/SEQ → CHD).
- Cambio de acorde: notas comunes siguen sin re-atacar.
- Detector: dos líneas, «Tocas» (teclas) y «CHD genera».
- Panel izquierdo en tres bloques apilados: Tonalidad (+SYNC DAW y estado), Detección, CHD. No se quita nada. Pestaña «CHD · ARP · SEQ».
- Escala de Live sin equivalente: usar sus intervalos exactos («Escala de Live: nombre»).
- SYNC DAW: propiedad del proyecto (como snapPinned), nunca la cambian presets. Ajustes de CHD sí van en presets.

## Sync con Live (probado en Live 12.4.3)
- VST3 no recibe tonalidad (sonda: ProcessContext sin kChordValid, sin kScaleEvent/kChordEvent).
- Vía: dispositivo Max for Live **REANIMA Link** (efecto MIDI antes de Reanima) que observa `live_set root_note / scale_mode / scale_intervals` y envía CC. Probado: llega en tiempo real.
- Live entrega CC a VST3 como cambios de parámetro: valor repetido no llega y el canal llega como 1. Protocolo: cada dato se envía como 127 (marca) y luego el valor; reenvío cada ~1 s. CC102 tónica 0–11, CC103 scale_mode, CC104 máscara bits 0–5, CC105 bits 6–11. Reanima consume CC102–105 y marca «Sin señal de REANIMA Link» tras ~2.5 s sin datos; con scale_mode apagado no aplica nada.
- La escala que ve M4L es la del selector del transporte; la de cada clip llega en Live 12.4.15.
- Interfaz del dispositivo: solo logo REANIMA + cuadro de texto con la tonalidad captada, fondo gris de Reanima. Logo como PNG y congelar (Freeze) en Max.

## Implementación prevista
- Una referencia tonal: `keyInUse()` (PluginProcessor.cpp ~1191) lee Live si SYNC está on y hay señal; `keyRootNow/keyScaleNow` alimentan CHD, ARP, SEQ y Ajustar a la escala. Escala personalizada: id `numScales` con máscara global atómica en `StepSeq::scaleOf`.
- No escribir KeyRoot/KeyScale desde Live (evita automatización/undo); menús atenuados con la tonalidad de Live a la vista.
- Flujo MIDI: entrada → (Ajustar a la escala si on) → CHD → ARP/SEQ → motor; con Acordes por paso: ARP/SEQ → CHD → motor. Con CHD on no se ajusta la salida de CHD. La tonalidad se captura al empezar cada acorde (sin saltos si Live cambia mientras suena); los mandos de CHD actúan en vivo con diff de notas.
- Strum con eventos pendientes por muestra; un note-off cancela su note-on pendiente. Al encender/apagar CHD: note-offs de lo que suena.
- Params nuevos antes de `FxSlotBase` (ids por texto: proyectos antiguos intactos).
