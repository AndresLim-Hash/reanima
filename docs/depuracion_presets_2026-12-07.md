# Depuración de los 300 presets generales: propuesta de 50 eliminaciones (07-12-2026)

Aprobada y aplicada el 07-12-2026: los 50 se han quitado y los sustituyen 50 nuevos (docs/presets_actuales_2026-12-07.md).

## Cómo se ha comparado

- **Parámetros**: cada preset cargado tal cual, con sus 400 parámetros normalizados. Se agrupan en 20 módulos y cada módulo pesa lo mismo, para que los muchos mandos de FX no dominen la comparación. Los módulos son: MOTOR · TIMBRE, GRANULAR, ENVOLVENTE, VOZ, BUCLE, PITCH ENV, MECANISMO, DRONE, FILTRO, ENV 2, LFO, MACROS, MATRIZ, FX, ARP · SEQ, SIDECHAIN, MASTER, STEP FX, SECCIONES y los patrones. Un cambio de motor, de tipo de filtro o de efecto cuenta entero.
- **Sonido**: cada preset grabado con dos samples muy distintos (un pluck y un chelo), con la misma frase: nota larga, nota grave, nota aguda y acorde. Se compara la forma del espectro en cada tramo y la envolvente en el tiempo.
- **Elección de parejas**: las dos medidas pesan lo mismo. Se toman las 50 parejas más parecidas, y cada preset aparece como mucho en una.
- **Cuál se queda**: el que más se distingue del resto del banco sin contar a su pareja (la distancia media a sus 5 presets más cercanos). A igualdad, el que trae patrón de ARP · SEQ o STEP FX. «Fiel al sample» se queda siempre, porque es el preset base.

**Cómo leer las columnas**
- **Parecido sonoro**: 50 % es lo que se parece una pareja cualquiera del banco; 100 % es idéntico.
- **Módulos distintos**: cuántos de los 20 módulos cambian entre los dos presets.
- **Puesto**: el percentil de parecido entre las 44 850 parejas posibles. 0,00 es la pareja más parecida de todas.

**Hallazgo:** «Marimba de madera» estaba repetida desde la 2.1.0, una vez en Natural y otra en Híbrido. Con dos presets del mismo nombre, las flechas no podían distinguirlos. La propuesta quita la de Híbrido (pareja 9).

**Escucha:** en `release/escucha_parecidos_2026-12-07/` está cada pareja grabada con el pluck: `NN_A_conservar_…` y `NN_B_quitar_…`.

## Las 50 parejas

| # | Se queda | Se quita | Parecido sonoro | Módulos distintos | Puesto | Diferencias principales | Motivo |
|---|---|---|---|---|---|---|---|
| 1 | **Fiel al sample** (Natural) | Mitad y mitad (Experimental) | 100 % | 1/20 | 0.00 | FX: ninguno / Split MS, Flanger, Delay | «Fiel al sample» es el preset base. «Mitad y mitad» suena prácticamente igual: sus efectos apenas se oyen. |
| 2 | **Piano con aire** (Natural) | Piano de verdad (Natural) | 94 % | 3/20 | 0.02 | ENVOLVENTE: Release; MOTOR · TIMBRE: Movimiento, Apagado; FX: los mismos (Reverb) con otros ajustes | «Piano de verdad» tiene otros presets muy cerca en el banco (distancia 0.004, frente a 0.005); «Piano con aire» tiene un carácter más propio. |
| 3 | **Saturación paralela** (Agresivo) | Banda partida (Experimental) | 89 % | 1/20 | 0.03 | FX: Compresor, Distorsión, Filtro, Reverb / Split LMH, Delay | «Banda partida» tiene otros presets muy cerca en el banco (distancia 0.001, frente a 0.001); «Saturación paralela» tiene un carácter más propio. |
| 4 | **Golpe aplastado** (Agresivo) | Rabia paralela (Agresivo) | 86 % | 2/20 | 0.08 | FX: Compresor, Distorsión, Utilidad / Distorsión, Filtro; MOTOR · TIMBRE: Golpe | «Rabia paralela» tiene otros presets muy cerca en el banco (distancia 0.002, frente a 0.002); «Golpe aplastado» tiene un carácter más propio. |
| 5 | **Feedback controlado** (Experimental) | Látigo de delay (Rítmico) | 89 % | 3/20 | 0.10 | ENVOLVENTE: Release, Decay; FX: Delay, Distorsión, Compresor / Delay, Chorus; MOTOR · TIMBRE: Fuerza → brillo | «Látigo de delay» tiene otros presets muy cerca en el banco (distancia 0.014, frente a 0.018); «Feedback controlado» tiene un carácter más propio. |
| 6 | **Fuzz con flanger** (Agresivo) | Distorsión en tres bandas (Agresivo) | 84 % | 1/20 | 0.10 | FX: Distorsión, Flanger, Compresor / Split LMH, Distorsión, Flanger | «Distorsión en tres bandas» tiene otros presets muy cerca en el banco (distancia 0.012, frente a 0.013); «Fuzz con flanger» tiene un carácter más propio. |
| 7 | **Aurora** (Atmósfera) | Horizonte (Cinemático) | 86 % | 2/20 | 0.11 | DRONE: Quinta, +2 oct; FX: Phaser, Reverb / Chorus, Reverb | «Horizonte» tiene otros presets muy cerca en el banco (distancia 0.015, frente a 0.016); «Aurora» tiene un carácter más propio. |
| 8 | **Kalimba coherente** (Percusivo) | Pizzicato de sala (Percusivo) | 92 % | 4/20 | 0.13 | ENVOLVENTE: Release, Caída sus.; MOTOR · TIMBRE: Vel → Ataque, Motor; GRANULAR: Textura | «Pizzicato de sala» tiene otros presets muy cerca en el banco (distancia 0.006, frente a 0.007); «Kalimba coherente» tiene un carácter más propio. |
| 9 | **Marimba eléctrica** (Híbrido) | Marimba de madera (Híbrido) | 90 % | 5/20 | 0.14 | ENVOLVENTE: Decay; MATRIZ: m1Amt, m1Dst; FX: Phaser, Reverb / Reverb | «Marimba de madera» tiene otros presets muy cerca en el banco (distancia 0.036, frente a 0.038); «Marimba eléctrica» tiene un carácter más propio. Además, resuelve el nombre repetido. |
| 10 | **Pistola de clavos** (Industrial) | Golpes en multi-tap (Rítmico) | 85 % | 3/20 | 0.15 | ENVOLVENTE: Decay, Release; FX: Distorsión, Delay / Bode, Delay; MOTOR · TIMBRE: Golpe | «Golpes en multi-tap» tiene otros presets muy cerca en el banco (distancia 0.005, frente a 0.010); «Pistola de clavos» tiene un carácter más propio. |
| 11 | **Arpa de metal** (Transformado) | Kalimba fantasma (Híbrido) | 85 % | 3/20 | 0.20 | ENVOLVENTE: Caída sus., Release; GRANULAR: Textura; FX: Bode, Reverb / Delay, Reverb | «Kalimba fantasma» tiene otros presets muy cerca en el banco (distancia 0.012, frente a 0.020); «Arpa de metal» tiene un carácter más propio. |
| 12 | **Drone de Tonos** (Atmósfera) | Drone que sigue al sample (Atmósfera) | 82 % | 3/20 | 0.21 | DRONE: Seguir, Estirar; FX: Chorus, Reverb / Reverb; MOTOR · TIMBRE: Warp | «Drone que sigue al sample» tiene otros presets muy cerca en el banco (distancia 0.010, frente a 0.011); «Drone de Tonos» tiene un carácter más propio. |
| 13 | **Ráfaga stutter** (Rítmico) | Hélice de flanger (Rítmico) | 84 % | 4/20 | 0.24 | ENVOLVENTE: Ataque, Release; FX: Delay / Flanger, Distorsión; LFO: lfo1Div | «Hélice de flanger» tiene otros presets muy cerca en el banco (distancia 0.018, frente a 0.019); «Ráfaga stutter» tiene un carácter más propio. |
| 14 | **Bajo sub** (Sintético) | Rugido sub (Agresivo) | 83 % | 4/20 | 0.27 | ENVOLVENTE: Decay, Release; VOZ: Glide; FX: ninguno / Distorsión, Filtro | «Rugido sub» tiene otros presets muy cerca en el banco (distancia 0.051, frente a 0.053); «Bajo sub» tiene un carácter más propio. |
| 15 | **Respiración lenta** (Atmósfera) | Bruma que respira (Atmósfera) | 83 % | 5/20 | 0.32 | MOTOR · TIMBRE: Movimiento, Respiración; ENVOLVENTE: Ataque; MATRIZ: m1Dst, m1Src | «Bruma que respira» tiene otros presets muy cerca en el banco (distancia 0.014, frente a 0.022); «Respiración lenta» tiene un carácter más propio. |
| 16 | **Marimba de madera** (Natural) | Pluck de cristal (Percusivo) | 84 % | 5/20 | 0.36 | MECANISMO: Tipo mecanismo; FILTRO: Región, Frecuencia; FX: Reverb / Delay, Reverb | «Pluck de cristal» tiene otros presets muy cerca en el banco (distancia 0.007, frente a 0.016); «Marimba de madera» tiene un carácter más propio. |
| 17 | **Pizzicato de cámara** (Natural) | Arpa pulsada (Natural) | 81 % | 3/20 | 0.41 | ENVOLVENTE: Caída sus., Release; MOTOR · TIMBRE: Motor, Fuerza → brillo; FX: los mismos (Reverb) con otros ajustes | «Arpa pulsada» tiene otros presets muy cerca en el banco (distancia 0.004, frente a 0.005); «Pizzicato de cámara» tiene un carácter más propio. |
| 18 | **Martillo de bus** (Rítmico) | Ping-pong de semicorcheas (Rítmico) | 82 % | 4/20 | 0.43 | FX: Compresor, Distorsión / Delay, Reverb; VOZ: Detune, Voces; ENVOLVENTE: Decay | «Ping-pong de semicorcheas» tiene otros presets muy cerca en el banco (distancia 0.007, frente a 0.007); «Martillo de bus» tiene un carácter más propio. |
| 19 | **Guitarra de púa** (Natural) | Guitarra de cristal (Híbrido) | 81 % | 3/20 | 0.45 | ENVOLVENTE: Caída sus., Release; FX: Distorsión, Chorus, Reverb / Chorus, Delay, Reverb; MOTOR · TIMBRE: Motor, Fuerza → brillo | «Guitarra de cristal» tiene otros presets muy cerca en el banco (distancia 0.006, frente a 0.010); «Guitarra de púa» tiene un carácter más propio. |
| 20 | **Cristales en suspensión** (Evolutivo) | Tormenta de granos (Cinemático) | 79 % | 4/20 | 0.55 | GRANULAR: Al revés, Pitch aleat.; ENVOLVENTE: Ataque; FX: Delay, Reverb / Reverb | «Tormenta de granos» tiene otros presets muy cerca en el banco (distancia 0.040, frente a 0.046); «Cristales en suspensión» tiene un carácter más propio. |
| 21 | **Niebla negra** (Oscuro) | Cristalización (Evolutivo) | 79 % | 7/20 | 0.64 | DRONE: -1 oct, Estirar; ENVOLVENTE: Ataque; FILTRO: Frecuencia, Resonancia | «Cristalización» tiene otros presets muy cerca en el banco (distancia 0.015, frente a 0.041); «Niebla negra» tiene un carácter más propio. |
| 22 | **Drone eterno** (Atmósfera) | Estación espacial (Atmósfera) | 78 % | 3/20 | 0.70 | DRONE: -1 oct, Tamaño FFT; FX: Reverb / Bode, Delay, Reverb; GRANULAR: Posición | «Estación espacial» tiene otros presets muy cerca en el banco (distancia 0.013, frente a 0.023); «Drone eterno» tiene un carácter más propio. |
| 23 | **Granos en tresillo** (Rítmico) | Tartamudeo inverso (Experimental) | 81 % | 5/20 | 0.70 | GRANULAR: Al revés, Ancho granos; MATRIZ: m2Amt, m2Dst; FX: Reverb / Delay | «Tartamudeo inverso» tiene otros presets muy cerca en el banco (distancia 0.061, frente a 0.062); «Granos en tresillo» tiene un carácter más propio. |
| 24 | **Shimmer** (Atmósfera) | Ruido rosa cantado (Experimental) | 80 % | 4/20 | 0.73 | DRONE: Armónicos, +1 oct; ENVOLVENTE: Release; GRANULAR: Posición | «Ruido rosa cantado» tiene otros presets muy cerca en el banco (distancia 0.010, frente a 0.011); «Shimmer» tiene un carácter más propio. |
| 25 | **Trémolo surf** (Rítmico) | Teclado eléctrico (Híbrido) | 86 % | 6/20 | 0.75 | MECANISMO: Tipo mecanismo; FX: Delay, Reverb / Phaser, Chorus, Reverb; ENVOLVENTE: Release | «Teclado eléctrico» tiene otros presets muy cerca en el banco (distancia 0.007, frente a 0.008); «Trémolo surf» tiene un carácter más propio. |
| 26 | **Órgano de soplo** (Híbrido) | Órgano de cuerda (Transformado) | 86 % | 5/20 | 0.80 | ENVOLVENTE: Release, Ataque; MECANISMO: Tipo mecanismo; FX: Chorus, Distorsión / Chorus, Reverb | «Órgano de cuerda» tiene otros presets muy cerca en el banco (distancia 0.029, frente a 0.037); «Órgano de soplo» tiene un carácter más propio. |
| 27 | **Violonchelo expresivo** (Natural) | Tensión de cuerdas (Cinemático) | 88 % | 6/20 | 0.96 | FILTRO: Filtro, Resonancia; LFO: lfo1Sync, lfo1Div; MATRIZ: m1Src, m1Amt | «Tensión de cuerdas» tiene otros presets muy cerca en el banco (distancia 0.028, frente a 0.048); «Violonchelo expresivo» tiene un carácter más propio. |
| 28 | **Supersaw de sample** (Sintético) | Supersierra gigante (Sintético) | 81 % | 4/20 | 1.07 | VOZ: Voces, Blend; FILTRO: Pendiente, Filtro; ENVOLVENTE: Sustain | «Supersierra gigante» tiene otros presets muy cerca en el banco (distancia 0.055, frente a 0.088); «Supersaw de sample» tiene un carácter más propio. |
| 29 | **Guitarra en llamas** (Agresivo) | Sierra de metal (Agresivo) | 74 % | 3/20 | 1.19 | ENVOLVENTE: Caída sus., Release; FX: Distorsión, Delay, Reverb / EQ, Distorsión, Compresor; VOZ: Vibrato | «Sierra de metal» tiene otros presets muy cerca en el banco (distancia 0.024, frente a 0.030); «Guitarra en llamas» tiene un carácter más propio. |
| 30 | **Cuerda tensa** (Oscuro) | Nubes de algodón (Atmósfera) | 84 % | 6/20 | 1.22 | MECANISMO: Tipo mecanismo; VOZ: Voces, Detune; ENVOLVENTE: Release | «Nubes de algodón» tiene otros presets muy cerca en el banco (distancia 0.036, frente a 0.060); «Cuerda tensa» tiene un carácter más propio. |
| 31 | **Cuenta atrás** (Cinemático) | Martinete (Industrial) | 82 % | 5/20 | 1.29 | ENVOLVENTE: Decay, Release; MATRIZ: m2Dst, m2Src; FX: Delay, Reverb / Bode, Compresor, Reverb | «Martinete» tiene otros presets muy cerca en el banco (distancia 0.029, frente a 0.038); «Cuenta atrás» tiene un carácter más propio. |
| 32 | **Pistón** (Rítmico) | Prensa hidráulica (Industrial) | 78 % | 4/20 | 1.33 | ENVOLVENTE: Decay, Release; FILTRO: Filtro, Frecuencia; FX: Compresor, Delay, Distorsión / Distorsión, Compresor, Bode, Filtro | «Prensa hidráulica» tiene otros presets muy cerca en el banco (distancia 0.017, frente a 0.019); «Pistón» tiene un carácter más propio. |
| 33 | **Cinta que se arrastra** (Atmósfera) | Cuerdas en el agua (Transformado) | 75 % | 4/20 | 1.39 | ENVOLVENTE: Sustain, Ataque; MECANISMO: Tipo mecanismo; FX: Chorus, Delay, Reverb / Phaser, Chorus, Reverb | «Cuerdas en el agua» tiene otros presets muy cerca en el banco (distancia 0.019, frente a 0.028); «Cinta que se arrastra» tiene un carácter más propio. |
| 34 | **Latido de tráiler** (Rítmico) | Tambor de guerra (Rítmico) | 79 % | 4/20 | 1.42 | PITCH ENV: Pitch env.; ENVOLVENTE: Decay, Release; FX: Distorsión, Delay, Reverb / Distorsión, Compresor, Reverb | «Tambor de guerra» tiene otros presets muy cerca en el banco (distancia 0.063, frente a 0.086); «Latido de tráiler» tiene un carácter más propio. |
| 35 | **Al revés** (Experimental) | Guitarra del revés (Transformado) | 73 % | 4/20 | 1.47 | MECANISMO: Tipo mecanismo; ENVOLVENTE: Release; FX: Reverb, Delay / Delay, Reverb | «Guitarra del revés» tiene otros presets muy cerca en el banco (distancia 0.044, frente a 0.053); «Al revés» tiene un carácter más propio. |
| 36 | **Flauta con aliento** (Natural) | Flauta de pulmón (Natural) | 86 % | 5/20 | 1.50 | ENVOLVENTE: Sustain, Release; MECANISMO: Tipo mecanismo; MOTOR · TIMBRE: Vel → Ataque, Modo sustain | «Flauta de pulmón» tiene otros presets muy cerca en el banco (distancia 0.039, frente a 0.041); «Flauta con aliento» tiene un carácter más propio. |
| 37 | **Campana de cristal** (Sintético) | Arpegio de cristal (Rítmico) | 73 % | 4/20 | 1.59 | ENVOLVENTE: Decay, Release; MATRIZ: m1Src, m1Amt; FX: los mismos (Delay, Reverb) con otros ajustes | «Arpegio de cristal» tiene otros presets muy cerca en el banco (distancia 0.050, frente a 0.065); «Campana de cristal» tiene un carácter más propio. |
| 38 | **Bajo de motor** (Agresivo) | Motor de corcheas (Rítmico) | 73 % | 6/20 | 1.63 | VOZ: Modo; ENVOLVENTE: Decay; FX: Distorsión, Utilidad / Compresor, Delay | «Motor de corcheas» tiene otros presets muy cerca en el banco (distancia 0.023, frente a 0.035); «Bajo de motor» tiene un carácter más propio. |
| 39 | **Puerta trance** (Rítmico) | Vaivén estéreo (Rítmico) | 80 % | 5/20 | 1.63 | VOZ: Voces, Ancho; ENVOLVENTE: Ataque, Release; LFO: lfo1Shape, lfo1Div | «Vaivén estéreo» tiene otros presets muy cerca en el banco (distancia 0.026, frente a 0.051); «Puerta trance» tiene un carácter más propio. |
| 40 | **Metamorfosis** (Evolutivo) | Instante congelado (Atmósfera) | 75 % | 5/20 | 1.69 | MATRIZ: m1Dst, m1Amt; FILTRO: Tipo, Resonancia; LFO: lfo2Rate, lfo3Rate | «Instante congelado» tiene otros presets muy cerca en el banco (distancia 0.035, frente a 0.082); «Metamorfosis» tiene un carácter más propio. |
| 41 | **Voz de cristal** (Híbrido) | Órgano de niebla (Oscuro) | 75 % | 4/20 | 1.70 | ENVOLVENTE: Ataque, Release; DRONE: +1 oct, Quinta; MATRIZ: m1Src, m1Amt | «Órgano de niebla» tiene otros presets muy cerca en el banco (distancia 0.028, frente a 0.031); «Voz de cristal» tiene un carácter más propio. |
| 42 | **Cuerdas con arco** (Natural) | Arpa de viento (Híbrido) | 81 % | 5/20 | 1.73 | ENVOLVENTE: Ataque, Decay; MECANISMO: Tipo mecanismo; VOZ: Vibrato | «Arpa de viento» tiene otros presets muy cerca en el banco (distancia 0.025, frente a 0.052); «Cuerdas con arco» tiene un carácter más propio. |
| 43 | **Lo-fi** (Experimental) | Espiral de Bode (Experimental) | 72 % | 4/20 | 1.87 | FILTRO: Filtro, Frecuencia; ENVOLVENTE: Release; MOTOR · TIMBRE: Bits, Downsample | «Espiral de Bode» tiene otros presets muy cerca en el banco (distancia 0.003, frente a 0.005); «Lo-fi» tiene un carácter más propio. |
| 44 | **Bajo de neurofunk** (Agresivo) | Wobble (Rítmico) | 72 % | 7/20 | 1.88 | VOZ: Ancho, Detune; FILTRO: Frecuencia, Resonancia; FX: Distorsión, Phaser, Utilidad / Distorsión, Compresor | «Wobble» tiene otros presets muy cerca en el banco (distancia 0.079, frente a 0.119); «Bajo de neurofunk» tiene un carácter más propio. |
| 45 | **Marea de armónicos** (Evolutivo) | Quinta celeste (Atmósfera) | 72 % | 5/20 | 2.03 | DRONE: Armónicos, Quinta; FILTRO: Filtro, Resonancia; FX: Reverb / Chorus, Reverb | «Quinta celeste» tiene otros presets muy cerca en el banco (distancia 0.013, frente a 0.026); «Marea de armónicos» tiene un carácter más propio. |
| 46 | **Pozo sin fondo** (Oscuro) | Calma antes de (Atmósfera) | 71 % | 6/20 | 2.22 | LFO: lfo2Sync, lfo2Div; ENVOLVENTE: Ataque; MATRIZ: m1Dst, m1Amt | «Calma antes de» tiene otros presets muy cerca en el banco (distancia 0.032, frente a 0.068); «Pozo sin fondo» tiene un carácter más propio. |
| 47 | **Pad infinito** (Atmósfera) | Ola de fase (Evolutivo) | 73 % | 5/20 | 2.28 | ENVOLVENTE: Sustain, Ataque; MOTOR · TIMBRE: Modo ADSR, Sustain; VOZ: Detune | «Ola de fase» tiene otros presets muy cerca en el banco (distancia 0.029, frente a 0.040); «Pad infinito» tiene un carácter más propio. |
| 48 | **Stab de house** (Sintético) | Acordes de garaje (Rítmico) | 70 % | 5/20 | 2.40 | VOZ: Ancho, Detune; MATRIZ: m1Src, m1Dst; FILTRO: Resonancia, Frecuencia | «Acordes de garaje» tiene otros presets muy cerca en el banco (distancia 0.025, frente a 0.073); «Stab de house» tiene un carácter más propio. |
| 49 | **Yunque** (Industrial) | Campana FM (Sintético) | 71 % | 4/20 | 2.46 | ENVOLVENTE: Decay, Release; FILTRO: Filtro, Frecuencia; FX: Bode, Compresor, Reverb / Bode, Chorus, Reverb | «Campana FM» tiene otros presets muy cerca en el banco (distancia 0.036, frente a 0.072); «Yunque» tiene un carácter más propio. |
| 50 | **Chicharra** (Agresivo) | Sirena furiosa (Agresivo) | 76 % | 7/20 | 2.50 | FILTRO: Filtro, Tipo; GRANULAR: Densidad, Grano; MOTOR · TIMBRE: Modo ADSR, Bits | «Sirena furiosa» tiene otros presets muy cerca en el banco (distancia 0.030, frente a 0.051); «Chicharra» tiene un carácter más propio. |

## Qué queda por categoría

| Categoría | Ahora | Tras quitar 50 |
|---|---|---|
| Natural | 15 | 12 |
| Transformado | 8 | 5 |
| Híbrido | 14 | 9 |
| Sintético | 25 | 23 |
| Rítmico | 40 | 30 |
| Arpegios | 18 | 18 |
| Secuencias | 16 | 16 |
| Efectos a ritmo | 16 | 16 |
| Percusivo | 10 | 8 |
| Agresivo | 23 | 18 |
| Industrial | 15 | 13 |
| Cinemático | 23 | 20 |
| Oscuro | 16 | 15 |
| Atmósfera | 26 | 19 |
| Evolutivo | 14 | 12 |
| Experimental | 21 | 16 |

Ninguna categoría se queda vacía. Los 50 nuevos van en categorías nuevas por estilo (urbano y latino, garage y bass, club, hip-hop), con nombres propios.
