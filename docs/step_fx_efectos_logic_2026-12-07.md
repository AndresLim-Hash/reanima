# STEP FX: los efectos del Step FX de Logic (07-12-2026)

## Qué tiene el Step FX de Logic

Fuente: el manual de Logic Pro para iPad (Apple), páginas de Step FX: introducción, procesadores, tipos de filtro,
controles globales y los tres apartados del modulador por pasos.

### Efectos
- **Filtro multimodo** (Cutoff, Resonance, Mix), con docenas de tipos:
  - paso bajo, paso banda y paso alto, en seis caracteres (Clean, Edgy, Gritty, Rich, Sharp, Smooth);
  - muesca y pico;
  - tres peines (Comb Pos, Comb Neg, Comb PM);
  - modulación en anillo;
  - cuatro distorsiones dentro del filtro: Bitcrusher, Dirt, Downsampler y Grit.
- **Mod FX**, un chorus que llega hasta el flanger (Delay, Rate, Depth, Feedback, Mix).
- **Delay** estéreo a tempo, con filtro propio (LP, BP, HP, LP+LoCut), Feedback y Mix.
- **Distortion** (Exciter, Dirt).
- **Reverb** (Time, Mix, Mode).
- **Puerta** (Gate Mix y Gate Add) y **panorama** como destinos.
- Los efectos van en serie y su orden se puede cambiar.

### Modulador
- Tres moduladores de hasta 128 pasos. Varios pueden mover el mismo parámetro (polirritmos).
- Por paso: nivel, encendido o apagado, duración (25, 50, 75 o 100 %) y ligado con el siguiente.
- Por modulador: Depth, Rate, Swing, y una envolvente Attack, Hold y Release con curvas.
- Patrones: guardar y cargar, copiar y pegar, formas de LFO, y patrones de fábrica.
- Operaciones sobre el patrón:
  - Random Full y Random Deviation;
  - desplazar un paso a izquierda o derecha;
  - doblar la duración;
  - Reverse e Invertir;
  - añadir el patrón duplicado, o duplicado al revés.
- Pad XY: hasta cuatro destinos a la vez, en tiempo real.
- Controles maestros: Input Gain, Mix y Output.

## Qué faltaba en Reanima, y se ha añadido

Antes, STEP FX tenía: Paso bajo, Paso alto, Volumen (la puerta), Panorama, Distorsión (Dirt), Delay, Reverb y Tono.

Nuevos, uno por carril, como los demás:

| Efecto | En Logic | Qué mueve el paso | Neutro |
|---|---|---|---|
| Paso banda | filtro BP | la frecuencia central (Q 2, 0 dB en el centro) | arriba |
| Muesca | filtro Notch | la frecuencia del hueco (Q 1,5) | arriba |
| Pico | filtro Peak | la frecuencia del pico (+9 dB, Q 4) | arriba |
| Peine | Comb Pos | la nota del peine, de 40 Hz a 4 kHz (realimentación 0,86, con el nivel compensado) | abajo |
| Anillo | RingMod | la frecuencia de la portadora, de 30 Hz a 3 kHz | abajo |
| Bitcrusher | Bitcrusher | los bits, de 16 a 2 | abajo |
| Downsampler | Downsampler | la frecuencia de muestreo, dividida hasta por 60 | abajo |
| Chorus | Mod FX | la mezcla (7-17 ms, a 0,6 Hz, los lados desfasados) | abajo |
| Flanger | Mod FX con Feedback | la mezcla (0,5-4,5 ms, a 0,2 Hz, realimentación 0,6) | abajo |
| Excitador | Distortion: Exciter | cuántos armónicos agudos se añaden (por encima de 2,5 kHz; tope 0,5, bajado de 0,8 para no pasar 6 dB de pico) | abajo |

- **Nombres.** El paso «arriba» o «abajo» es donde el efecto no hace nada. En los filtros nuevos, como en Paso bajo, el
  último 10 % del recorrido se funde con la señal seca. En los demás, el primer 10 % entra desde seco. Así el paso
  neutro es la señal misma, bit a bit.
- **Compatibilidad.** Los efectos nuevos van al final de la lista interna. Los carriles y presets guardados antes
  suenan igual.
- **Menú del efecto.** Va por grupos: Filtros; Nivel y espacio; Color; Modulación; Envíos. El nombre del efecto se
  encoge un poco si no cabe en su casilla (como mucho al 75 %, unos 8 px).
- **Dado.** Cada efecto nuevo tiene su forma de azar. Por ejemplo, el Peine salta entre notas y Bitcrusher,
  Downsampler, Chorus, Flanger y Excitador entran en algunos pasos.
- **No se ha tocado** ningún otro efecto ni ninguna otra parte del plugin.

### Lo que no se ha copiado (decisión: son funciones del modulador, no efectos)
Swing, duración y ligado por paso, la envolvente AHR, las operaciones del patrón, el pad XY y el orden de los
efectos. Están en la lista de recomendaciones; hay que decidir cuáles se hacen.

## Pruebas
- **ReanimaTests**, 21 comprobaciones nuevas:
  - el paso neutro de cada efecto nuevo es la señal misma, bit a bit;
  - Paso banda deja su banda (−0,3 dB) y quita lo demás (−21,6 dB);
  - Muesca quita el tono (−11,6 dB);
  - Pico sube unos +9 dB (se bajó de +12 dB para no subir el nivel de los presets);
  - Peine afinado mantiene el nivel (−0,3 dB) y desafinado lo quita (−20,6 dB);
  - Anillo mueve el tono de 220 Hz a 79 Hz;
  - Bitcrusher, Downsampler, Chorus, Flanger y Excitador cambian el sonido sin saltos de nivel.
- Escucha: `release/escucha_step_fx_nuevos_2026-12-07` (pad y pluck por efecto, con LEEME).

## Segunda tanda (07-12-2026): la lista recomendada y el modulador
El usuario pidió las 9 recomendaciones y las funciones del modulador de Logic. El punto 8 (tiempo y realimentación del
delay por paso) son dos efectos, así que entran 10. Siguen al final de la lista interna: los patrones guardados suenan
igual.

| Efecto | Grupo | Qué mueve el paso | Neutro |
|---|---|---|---|
| Repetidor | Tiempo | el trozo que se repite desde el inicio del paso (1/8, 1/16, 1/32, 1/64, 1/128) | abajo |
| Reverse | Tiempo | la mezcla; el paso suena al revés lo que sonó justo antes | abajo |
| Frenado | Tiempo | cuánto frena la cinta (al máximo se para al final del paso) | abajo |
| Congelar | Tiempo | la mezcla; repite en bucle los 90 ms antes del paso | abajo |
| Media vel. | Tiempo | la mezcla; el paso a media velocidad (una octava abajo) | abajo |
| Phaser | Modulación | la frecuencia del phaser (150 Hz a 6 kHz; 4 etapas, realimentación) | abajo |
| Vocal | Filtros | la vocal: a, e, i, o, u (tres formantes) | abajo |
| Anchura | Nivel y espacio | de mono (abajo) a 2,5 veces los lados (arriba) | centro |
| Eco tiempo | Envíos | el tiempo del eco (1/32 a 1/2); 0 no manda nada y la cola sigue | abajo |
| Eco realim. | Envíos | la realimentación del eco a corchea con puntillo (hasta 95 %, oscura) | abajo |

**El modulador.**
- **Swing**, por carril: retrasa cada segundo paso, hasta tres cuartos (75 %).
- **Envolvente por paso**, por carril: Ataque, Mantener y Caída, como partes del paso. El efecto entra desde neutro, se
  queda y vuelve a neutro.
- **Duración**, por paso: la parte del paso en la que actúa; el resto queda neutro.
- **Ligado**, por paso: el paso no vuelve a empezar, así que no hay ataque nuevo ni se reinician Repetidor, Reverse,
  Frenado, Congelar ni Media vel. Su valor desliza hasta el del paso siguiente.
- **Modos de dibujo.** Abajo se elige qué dibuja el ratón: Valor, Duración o Ligado.
- **OPS**, por carril: Invertir (dentro de su rango), Al revés, Desplazar a la derecha o a la izquierda, Duplicar,
  todos los pasos enteros y quitar los ligados.
- **Pad XY.** Dos parámetros automatizables, «XY: X» y «XY: Y», que empiezan arriba a la derecha. Cada eje tiene dos
  destinos: la Profundidad, el Deslizar o el Swing de un carril, o la Mezcla de todo STEP FX. Mientras un control
  tiene destino, el pad manda sobre él y su etiqueta pasa a decir «XY».
- **Patrones guardados.** Un carril sin tocar en el modulador se guarda con el mismo texto de siempre. Los presets y
  proyectos anteriores no cambian.

**Pruebas nuevas** (ReanimaTests):
- el paso neutro de los 10 efectos es la señal misma, bit a bit;
- Repetidor, Reverse, Frenado, Congelar, Media vel. (220 → 110 Hz), Anchura (mono / ×2,5) y los dos ecos hacen lo que
  dicen, con el nivel en un margen razonable;
- Swing, Duración, Ataque, Mantener y Caída, Ligado, OPS y pad XY;
- todo se guarda y se vuelve a leer igual.

**Escucha:** `release/escucha_step_fx_modulador_2026-12-07`.
