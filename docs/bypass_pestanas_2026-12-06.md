# Interruptores de encendido en las pestañas (06-12-2026)

## Qué cambia

- **Ya no hay «?» junto al nombre de cada pestaña.** Las guías de las pestañas siguen en el menú del «?» general, en
  la esquina: «Guía de SAMPLE», «Guía de FILTRO · MOD», y así con todas.
- **En su lugar hay un botón de encendido** (el símbolo de power) en cinco pestañas: **FILTRO · MOD**, **MATRIZ**,
  **ARP · SEQ**, **FX** y **STEP FX**.
  - Encendido: el botón va en el color de acento.
  - Apagado: el botón y el nombre de la pestaña se ven en gris atenuado. Así se nota de un vistazo qué está apagado
    sin abrir la pestaña.
- SAMPLE y EDICIÓN no llevan interruptor: son el sonido mismo.

## Qué apaga cada uno

| Pestaña | Apagada |
|---|---|
| FILTRO · MOD | El filtro deja de actuar. ENV 2, los tres LFO y las cuatro macros dejan de modular: las filas de la MATRIZ que salen de ellos no hacen nada. |
| MATRIZ | Ninguna fila de la matriz modula nada. |
| ARP · SEQ | Es el mismo encendido del módulo de siempre. Las notas llegan tal cual se tocan. |
| FX | La cadena Main y los dos buses quedan fuera. El sonido pasa limpio a STEP FX y a MASTER. |
| STEP FX | Es el mismo encendido de siempre. Ahora entra y sale con un fundido. |

Los ajustes de la pestaña no se pierden: al encenderla vuelve a sonar exactamente igual.

Los interruptores son parámetros normales:
- se guardan con el proyecto y con los presets;
- se pueden automatizar en Live;
- entran en Deshacer y en A/B.

## Sin clics

- **FX y STEP FX:** cruzan con la señal limpia en 30 ms. Al apagarse del todo se vacían sus colas, así que al
  encenderlos de nuevo no reaparece un eco viejo; entran desde limpio con el mismo fundido.
- **El filtro:** se funde en cada voz, muestra a muestra, en 40 ms. Al volver, arranca desde limpio.
- **Las modulaciones** (MATRIZ y las de FILTRO · MOD): bajan a cero en 40 ms.
- **ARP · SEQ con teclas pulsadas:**
  - Al apagarlo, las notas del arpegiador terminan y el acorde que tienes pulsado suena tal cual.
  - Al encenderlo, ese acorde deja de sonar directo y el arpegiador lo toma.
  - Ninguna nota se queda colgada ni muda. Antes, encenderlo con un acorde pulsado podía dejar notas colgadas.

Con todo encendido, el audio sigue exactamente el mismo camino que antes: el sonido no cambia.

## Pruebas

**Audit, modo `secciones` (también en la pasada completa): 22 comprobaciones, 0 fallos.**

La prueba usa un acorde sostenido que pasa por todo a la vez:
- un filtro movido por el LFO 1;
- una fila de la MATRIZ propia (Velocidad a Pan);
- un delay y un chorus;
- un preset de STEP FX.

Para FILTRO · MOD, MATRIZ, FX y STEP FX se comprueba:
- **Apagada desde el principio = sus ajustes apagados a mano**, idéntico bit a bit (por ejemplo, FX apagado suena
  igual que con sus efectos apagados uno a uno).
- **El interruptor cambia el sonido.**
- **Apagada a mitad del acorde:** tras el fundido suena como apagada. Antes de pulsar, suena idéntica a encendida.
- **Sin salto en el momento de pulsar:** el salto más brusco de la onda en los 60 ms de cada pulsación no supera al
  que hay en ese mismo momento sin tocar el interruptor.
  - Filtro: 0,013 frente a 0,029.
  - Matriz: 0,015 frente a 0,029.
  - FX: 0,019 frente a 0,032.
  - STEP FX: igual.
  - La primera versión del filtro cambiaba la mezcla a saltos de bloque y daba 0,27. Por eso ahora se funde dentro de
    cada voz.
- **Ni un clic más** que sin tocar el interruptor.

Para ARP · SEQ:
- Apagado con el acorde pulsado, el acorde sigue sonando al mismo nivel que sin arpegiador (0,2 dB de diferencia).
- Encendido de nuevo, arpegia el acorde.
- Al soltar las teclas, silencio total: ninguna nota colgada.

**RtCheck:** cada interruptor, pulsado sin parar con un acorde, con filtro, matriz, reverb, delay, STEP FX y ARP
ocupados. Ni una reserva de memoria en el audio.

**Snapshot:**
- FILTRO · MOD, MATRIZ, ARP · SEQ, FX y STEP FX tienen su interruptor, y cada uno enciende y apaga su parámetro.
- SAMPLE y EDICIÓN no llevan nada.
- Las guías de cada pestaña se abren en su pestaña.

## Falta

- Probarlo en Live con la canción en marcha.

## Captura

`docs/capturas_bypass_pestanas_2026-12-06/pestanas_con_interruptores.png`: la fila de pestañas con FILTRO · MOD, MATRIZ y FX encendidas y ARP · SEQ y STEP FX apagadas (en gris).
