# Pendientes decididos el 30-11-2026 (después de 2.2.0)

Sin instalar ni confirmar en git. Escucha: `release/escucha_pendientes_2026-11-30/` (ver LEEME.txt).

## Cambios
| Punto | Qué se hizo |
|---|---|
| D: Respiración y Variación | Recorrido ×4, solo en el motor D (B y los demás no cambian). |
| D: mandos | «Transitorio (ms)» oculto en D (ya en 2.2.0). Grano, Fundido gran. y Mezcla gran. atenuados si el sustain no es sostenido; Spray y Movimiento, salvo con sustain sostenido granular. |
| F con kicks | El golpe grave se convierte en drone limpio (`droneHitAsIs = false`). |
| F arranque | La envolvente detectada de F ya no sube por encima de su nivel sostenido: relleno de granos y drone quedan al mismo nivel (antes la voz entraba ~9 dB por encima). Se retiró el ajuste adaptativo del relleno. |
| F en segundo plano | Un hilo de trabajo prepara los fotogramas de F; el hilo de audio solo reproduce y termina un fotograma si va tarde. Misma latencia, salida idéntica al bit (hilo sí/no: pluck, cello, kick, curva, tamaño 0). `DRONE_THREAD=0` lo desactiva en Batch/CpuBench. |

## CPU del hilo de audio (F, cello; sin hilo → con hilo)
| Búfer | Escenario | Bloques por encima del 100 % |
|---|---|---|
| 64 @ 96 kHz | improvisa / acordes / 32 voces | 1502→0 / 3711→1 / 2434→0 |
| 256 @ 48 kHz | acordes / cambio cada 0,4 s | 113→35 / 55→0 |
| 256 @ 96 kHz | acordes / 32 voces | 1093→2 / 111→0 |

Media en acordes 64 @ 96 kHz: 75 % → 50 %.

## Pruebas
- ReanimaTests: todo pasa («engine F 8 notes at 1.4 s FFT»: peor bloque 2,01 ms de 5,33).
- ReanimaAudit: 625 comprobaciones, 0 fallos.
- ReanimaRtCheck: todo pasa. ReanimaSnapshot: UI OK.
- ReanimaHostCheck: solo «al reabrir conserva el tamaño» (1025 en vez de 1230), igual que el 2.2.0 instalado; depende de la pantalla.
