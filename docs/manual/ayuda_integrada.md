# Ayuda integrada de Reanima: inventario generado

Generado por `docs/manual/extraer_ayuda.py` a partir de lo que el plugin muestra (`ReanimaSnapshot <carpeta> manual`).
**No se edita a mano:** los textos se cambian en el código y se vuelve a generar. Qué archivo manda:

| Texto | Archivo fuente |
|---|---|
| Tooltips de parámetros y efectos | `Source/HelpText.cpp` (`Help::forParam`, `forFxType`, `forFxParam`) |
| Tooltips de botones, dibujos y medidores | junto a cada control (`setTooltip` en `Source/*.cpp`) |
| Guías de página (3 niveles) | `Source/TabGuides.cpp` |
| Bienvenida y Guía rápida | `Source/NuevaUi.cpp` (`tourSteps`, `quickSteps`) |
| Manuales PDF | `docs/manual/guia_rapida.html`, `docs/manual/guia_completa.html` (+ `estilo.css`, `diagramas/`) |

## 1. Tooltips de los parámetros

278 parámetros (las ranuras de efecto se documentan aparte).

| id | Nombre | Opciones | Tooltip |
|---|---|---|---|
| `engine` | Motor | A · Reconstrucción · B · Reenvolvente · C · Resíntesis · D · Híbrido · E · Granular · F · Drone Maker | Cómo rehace Reanima tu sample.<br>A · Reconstrucción: el sample tal cual; si tu envolvente pide más de lo que tiene, lo completa. El más natural.<br>B · Reenvolvente: lo estira con granos para que siga tu envolvente.<br>C · Resíntesis: lo rehace con senos y ruido.<br>D · Híbrido: como B, pero conserva el golpe original.<br>E · Granular: una nube de granos.<br>F · Drone Maker: lo estira hasta mil veces y lo vuelve un drone. |
| `sustainMode` | Modo sustain | Loop · Granular · Freeze | Con qué se mantiene la nota cuando el sample ya no da más.<br>Loop: un bucle sin costuras. Granular: granos del sample que se mueven. Freeze: un instante congelado que respira.<br>Motores B y D, con Sustain Sostenido o Modo ADSR Sintetizador (en Natural no se llega a oír). |
| `sustainType` | Sustain | Natural (pedal) · Sostenido | Natural: la nota cae como en el sample, como un piano con el pedal pisado.<br>Sostenido: la nota se mantiene mientras pulsas la tecla, como un sintetizador (Caída sus. no actúa).<br>Motores A, B, C y D. |
| `stretch` | Stretch |  | Estira o encoge el sample para que el ataque y el decay duren lo que marcan Ataque y Decay, sin cambiar la afinación. Apagado, la envolvente sólo cambia el volumen. Sólo se nota si tu envolvente es distinta de la detectada.<br>Motores B, C y D. |
| `flatten` | Aplanar |  | Quita los altibajos de volumen del sample antes de aplicar tu envolvente: a 0 % respeta su forma, a 100 % queda plano. Súbelo si el sample tiene trémolo o golpes que no quieres repetir.<br>Motores B, C y D. |
| `grainMs` | Grano |  | Duración de cada grano. Corto suena más granulado; largo, más suave.<br>Motores B, D y E (en B y D se nota sobre todo con Sustain Sostenido). |
| `spray` | Spray |  | Cuánto se dispersan los granos alrededor de su posición. Más Spray, sonido más difuso.<br>Motor E; en B y D, con Modo sustain Granular. |
| `granSpeed` | Deriva |  | A qué velocidad y en qué sentido avanzan los granos mientras suena la nota: a 0 se quedan quietos (congelado), a +100 % avanzan como el sample, en negativo retroceden.<br>Motor E; en B y D, con Modo sustain Granular. |
| `breath` | Respiración |  | Un vaivén lento de volumen y afinación en la nota mantenida, como el arco o el aliento de un músico.<br>Motores A, B, C y D, con Sustain Sostenido o Modo ADSR Sintetizador. |
| `transientMs` | Transitorio |  | Cuánto dura el golpe original que se conserva al principio de la nota, antes de los senos.<br>Motor C. |
| `transientGain` | Golpe (C, D) |  | Golpe: el volumen de lo que golpea en el sample (el macillo, la púa, el ataque). Súbelo para más pegada, bájalo para una entrada más suave. En el motor D son todos los golpes del sample, y al mínimo desaparecen; en el C, el principio de la nota.<br>Motores C y D. |
| `startPos` | Inicio |  | Dónde empieza a sonar la nota dentro del sample. También se arrastra la línea INICIO de la forma de onda. Pásalo del golpe para quitarle el ataque a un sonido. |
| `reverse` | Reverse |  | Toca el sample al revés. Reanima vuelve a analizarlo y pone la envolvente en los valores detectados. |
| `transpose` | Transponer |  | Sube o baja la afinación en semitonos (±48). |
| `fine` | Fino |  | Afinación fina, en centésimas de semitono (±100). |
| `snapC` | Snap a C |  | Afina el sample al Do más cercano a su nota (un La2 sube a Do3), para que el teclado quede en tono. Si no se detecta la nota, usa la del nombre del archivo («Piano_C4»). Es tu preferencia: se queda aunque cambies de preset o uses el dado. |
| `bits` | Bits |  | Resolución del sonido. A 24 no cambia nada; cuanto más baja, más sucio y digital. Prueba 12 para un sampler de los 80. |
| `downsample` | Downsample |  | Muestreo: baja la frecuencia de muestreo para un color lo-fi (1x no cambia nada). Suena igual a cualquier frecuencia del proyecto. |
| `variation` | Variación |  | Hace cada nota algo distinta en afinación, volumen y brillo, para que las repeticiones no suenen idénticas. No toca el ataque ni la envolvente.<br>Motores A, B, C y D. |
| `bow` | Arco/aliento |  | Gesto (arco o aliento): cuanto más lento es el Ataque, más oscura empieza la nota y se abre al llegar arriba, como un arco o un soplo. En el motor A actúa cuando alargas el Ataque bastante más que el del sample. |
| `relDark` | Apagado |  | Apagado: los agudos se apagan antes que los graves, como en una cuerda o un piano, al soltar la tecla y mientras la nota cae. |
| `velBright` | Fuerza → brillo |  | Brillo (fuerza → brillo): cuanto más suave tocas, más oscura suena la nota, como en un instrumento real. A 0, todas igual de brillantes. |
| `relNoise` | Mecanismo |  | Mecanismo: volumen del gesto de un instrumento real que acompaña a la nota (elige el tipo en el menú del título TIMBRE): un golpe al pulsar, otro al soltar y, con Arco y Soplo, su roce o aire mientras suena. A 0, apagado. |
| `partials` | Parciales |  | Cuántos senos rehacen el sonido. Menos suena más simple y gasta menos CPU.<br>Motor C. |
| `noiseLevel` | Ruido (C) |  | Volumen de la parte de ruido del sonido: aire, roce, soplido.<br>Motor C. |
| `ampA` | Ataque |  | Ataque: tiempo hasta el máximo volumen. Empieza en el valor detectado en el sample; más largo, entrada progresiva. |
| `ampCurve` | Curva |  | Curva: la forma del Ataque. Por debajo de 1 sube rápido al principio; por encima, arranca lento y acelera. |
| `ampD` | Decay |  | Decay: tiempo que tarda en caer del máximo al nivel de Sustain. |
| `ampS` | Sustain |  | Sustain: el nivel que se mantiene mientras sigue pulsada la tecla. En el motor A, si es mayor que el del sample, Reanima completa lo que falta. |
| `ampFade` | Caída sus. |  | Caída sus.: cuántos dB por segundo cae el Sustain, como una nota de piano que se apaga. A 0 no cae.<br>Con Sustain Natural. |
| `ampR` | Release |  | Release: tiempo que tarda la nota en apagarse al soltar la tecla. En el motor A, con la envolvente cambiada, nunca baja de 60 ms para que el final no golpee. |
| `velAmp` | Vel → Amp |  | Vel → Amp: cuánto cambia el volumen con la fuerza de la nota. A 0, todas suenan igual de fuertes. |
| `polyMode` | Modo | Poly · Mono · Legato | Poly: varias notas a la vez (hasta 32).<br>Mono: una sola nota.<br>Legato: una sola nota, que no vuelve a atacar si la anterior sigue pulsada. |
| `glide` | Glide |  | Tiempo que tarda el tono en deslizarse de una nota a la siguiente. Para bajos y leads, con Mono o Legato. |
| `unison` | Voces |  | Voces: copias de cada nota sonando a la vez (de 1 a 16), para dar cuerpo y anchura. Cada voz gasta CPU.<br>En ONE SHOT. |
| `uniDetune` | Detune |  | Detune: cuánto se separan en afinación las Voces. Fino al principio, amplio al final (al 100 %, ±50 cents las exteriores).<br>Con Voces por encima de 1. |
| `uniBlend` | Blend |  | Blend: volumen de las Voces exteriores respecto a la central.<br>Con Voces por encima de 1. |
| `uniWidth` | Ancho |  | Ancho: separación estéreo de las Voces.<br>Con Voces por encima de 1. |
| `volume` | Volumen |  | Volumen general, después de los efectos y antes de MASTER (en SALIDA). Empieza en -6 dB para dejar sitio a acordes y efectos. El medidor de SALIDA muestra lo que sale de verdad, después de MASTER, en dBFS; el limitador de MASTER baja los picos hasta su Techo, sin recortar. |
| `stereoWidth` | Stereo Width |  | Stereo Width: abre o cierra el estéreo sin tocar el centro (Mid/Side). 100 %: el sonido tal cual, sin ningún cambio. 0 %: mono. Más de 100 %: más ancho, hasta 150 %. La suma en mono no cambia nunca. Va antes de Graves mono, que deja el bajo en mono por ancho que sea. La barra de fase, bajo Mono, mide la correlación de la salida: verde a la derecha, seguro en mono; rojo a la izquierda, se cancela al sumar a mono. |
| `monoOut` | Mono |  | Mono: suma los dos canales en uno, después de los efectos. Para comprobar cómo suena en mono o centrar el sonido. |
| `envLock` | Fijar ADSR |  | Candado cerrado: al cargar otro sample, la envolvente se queda como está. Abierto: toma los valores detectados en el sample nuevo. |
| `envMode` | Modo ADSR | Remodelar el sample · Sintetizador | Remodelar: tu ADSR cambia la forma del sample y conserva su carácter; con los valores detectados suena como el original.<br>Sintetizador: el sample se vuelve un tono continuo y plano y tu ADSR lo modela desde cero, como en un sintetizador clásico.<br>Cambiar de modo no mueve ningún mando. Motores A, B, C y D, en ONE SHOT. |
| `punch` | Golpe |  | Golpe: si pones un Ataque más rápido que el del sample, crea la pegada que le falta con los agudos del propio sonido.<br>Motor A, con un Ataque más corto que el detectado. |
| `atAmount` | Aftertouch |  | Aftertouch: cuánto responde el sonido a la presión de la tecla (también al aftertouch polifónico y al soplo, CC2): apretar abre el brillo, sube el volumen y añade vibrato. |
| `vibDepth` | Vibrato |  | Vibrato: profundidad del vibrato de la rueda de modulación (y del aftertouch). Al máximo, ±50 cents. |
| `vibRate` | Vel. vibrato |  | Vel. vibrato: velocidad de ese vibrato. |
| `bendRange` | Bend |  | Bend: semitonos que mueve la rueda de pitch en su extremo. |
| `grainPos` | Posición |  | De qué punto del sample salen los granos (motor E) o desde dónde lee el drone (motor F), sin contar los silencios del principio y del final. La zona GRANULAR o DRONE de la forma de onda lo muestra.<br>Motores E y F. |
| `grainDensity` | Densidad |  | Granos que nacen por segundo. Pocos suenan a partículas sueltas; muchos, a una nube continua.<br>Motor E. |
| `grainPitch` | Pitch aleat. |  | Pitch aleat.: cada grano se desafina al azar hasta estos semitonos, arriba o abajo. Da brillo y movimiento.<br>Motor E. |
| `grainReverse` | Al revés |  | Al revés: qué parte de los granos suena al revés.<br>Motor E. |
| `grainWidth` | Ancho granos |  | Ancho granos: cuánto se reparten los granos por el estéreo.<br>Motor E. |
| `grainMix` | Textura |  | Textura: mezcla una nube de granos del propio sample con la nota, sin cambiar de motor. Sigue a la nota y a tu envolvente.<br>Motores A, B, C y D. |
| `endPos` | Final |  | Final: dónde termina el sample (la línea FINAL del editor). En el motor A, si tu envolvente pide más, Reanima sigue el sonido desde ahí; en B y D con Sostenido, su fuente de sostenido toma el relevo antes del Final.<br>Motores A, B, C y D (en LOOP, FINAL es el final de la Ventana). |
| `fadeIn` | Fundido entrada |  | Fundido entrada: fundido al empezar la nota, desde el Inicio. Quita el clic de empezar en mitad de un sonido.<br>Motores A, B, C y D. |
| `fadeOut` | Fundido salida |  | Fundido salida: fundido antes del Final, para que el sample se apague suave en vez de cortarse.<br>Motores A, B, C y D. |
| `loopOn` | Bucle |  | Repite la zona entre Inicio bucle y Fin bucle mientras suena la nota, como un sampler clásico. En B y D sustituye a la fuente de sostenido; en C, al punto de sostenido.<br>Motores A, B, C y D (en LOOP manda la Ventana). |
| `loopStart` | Inicio bucle |  | Inicio bucle: dónde empieza la zona que se repite, dentro de INICIO y FINAL. También se arrastra la línea verde de la forma de onda.<br>Motores A, B, C y D, con Bucle On. |
| `loopEnd` | Fin bucle |  | Fin bucle: dónde termina la zona que se repite, dentro de INICIO y FINAL. También se arrastra la línea verde de la forma de onda.<br>Motores A, B, C y D, con Bucle On. |
| `loopXfade` | Cruce |  | Cruce: fundido entre el final y el principio del bucle, para que el salto no se oiga. De 30 a 60 ms suele bastar. En LOOP, el cruce de la Ventana al volver de FINAL a INICIO (el asa verde antes de FINAL en el editor).<br>Motor A con Bucle On (en B, C y D lo funden sus granos), y LOOP Normal con Ventana. |
| `sampleGain` | Ganancia |  | Ganancia: volumen del sample antes de todo lo demás. |
| `normalize` | Normalizar |  | Normalizar: sube o baja el sample para que su pico llegue a 0 dB.<br>Con Auto Gain apagado. |
| `pitchEnvAmt` | Pitch env. |  | Pitch env.: cuántos semitonos se desplaza el tono al empezar la nota antes de volver a su sitio. Positivo cae como un 808 o un tom; negativo, sube. |
| `pitchEnvTime` | Tiempo pitch |  | Tiempo pitch: lo que tarda el tono en volver a su sitio.<br>Con Pitch env. distinto de 0. |
| `mechType` | Tipo mecanismo | Piano · Púa · Arco · Tecla · Soplo · Del sample · Piano real · Pulsado real · Arco real · Soplo real · Púa guitarra | Qué gesto real acompaña a la nota. » marca el que mejor encaja con este sample.<br>Piano: tecla, macillo, apagador y pedal (sintes y plucks). Piano real: pianos, Rhodes, Wurlitzer y clavinet.<br>Púa / Púa guitarra / Pulsado real: púa o dedo sobre cuerda.<br>Arco / Arco real: mordida, roce y salida del arco.<br>Tecla: órgano o clave. Soplo / Soplo real: lengua y aire.<br>Del sample: el propio ataque del sample, a la altura de la nota. |
| `mechAdapt` | Adaptar |  | Adaptar: cuánto se funde el gesto con el sample (cae en su primer pico, toma su color y resuena en la nota). A 0, la grabación del gesto tal cual. No actúa con Del sample. |
| `mechDown` | Entrada |  | Entrada: volumen del golpe al pulsar la tecla (macillo, púa, mordida del arco, lengua, pedal al pisarlo), sobre Mecanismo. A -60 dB no suena. |
| `mechUp` | Salida |  | Salida: volumen del golpe al soltar la tecla (apagador, dedos parando la cuerda, arco al dejarla, pedal al soltarlo), sobre Mecanismo. A -60 dB no suena. |
| `mechOn` | Mecanismo on |  | Enciende o apaga Mecanismo sin tocar sus ajustes, para comparar el sample con y sin su gesto. |
| `warpMode` | Warp | Re-Pitch · Tonos · Textura | Qué pasa al tocar lejos de la nota del sample.<br>Re-Pitch: sampler clásico; más agudo, más rápido y más corto.<br>Tonos: misma duración y mismo timbre. Para notas con tono claro (voces, vientos, cuerdas, bajos, teclas). Si el sample es un acorde o no tiene un tono estable, Reanima usa Textura y el menú dice «Tonos → Textura».<br>Textura: misma duración; el timbre sube y baja con la nota. Para pads, acordes y ruidos.<br>En el motor E sólo actúa mientras la nube avanza (Deriva distinta de 0). |
| `droneStretch` | Estirar |  | Cuántas veces más despacio se lee el sample: a x1 avanza a su velocidad; a x1000, un segundo dura más de un cuarto de hora. No actúa con Congelar.<br>Motor F. |
| `droneFreeze` | Congelar |  | Detiene la lectura: el drone se queda en un solo instante del sonido.<br>Motor F. |
| `droneSize` | Tamaño FFT | 0,04 s · 0,09 s · 0,17 s · 0,34 s · 0,7 s · 1,4 s | Tamaño de cada trozo que analiza el drone. Pequeño conserva movimiento y suena más áspero; grande, más liso y difuminado. A 96 kHz o más, el mayor se limita a 0,7 s.<br>Motor F. |
| `droneHarm` | Armónicos |  | Deja sólo los armónicos de la nota del sample (si tiene una nota clara): convierte ruidos y texturas en un drone afinado.<br>Motor F. |
| `droneHarmWidth` | Ancho arm. |  | Ancho arm.: anchura de cada armónico que deja Armónicos, en cents. Estrecho suena puro y cristalino; ancho, más natural.<br>Motor F, con Armónicos por encima de 0. |
| `droneTonal` | Tono/ruido |  | Tono/ruido: hacia la derecha deja sólo lo tonal; hacia la izquierda, sólo el ruido. En el centro no cambia nada.<br>Motor F. |
| `droneSpread` | Spread |  | Ensancha cada pico del espectro: el drone se vuelve más difuso, como un coro o el viento.<br>Motor F. |
| `droneSub2` | -2 oct |  | Añade una copia dos octavas por debajo. El volumen total se mantiene.<br>Motor F. |
| `droneSub1` | -1 oct |  | Añade una copia una octava por debajo. El volumen total se mantiene.<br>Motor F. |
| `droneFifth` | Quinta |  | Añade una copia una quinta por encima. El volumen total se mantiene.<br>Motor F. |
| `droneUp1` | +1 oct |  | Añade una copia una octava por encima (con +2 oct, el efecto shimmer). El volumen total se mantiene.<br>Motor F. |
| `droneUp2` | +2 oct |  | Añade una copia dos octavas por encima. El volumen total se mantiene.<br>Motor F. |
| `droneShift` | Desplazar |  | Desplazar: mueve todas las frecuencias los mismos hercios. Rompe la relación entre armónicos: suena metálico e inarmónico.<br>Motor F. |
| `droneWidth` | Estéreo |  | Estéreo: a 0, los dos canales comparten fase y el drone suena igual en mono; a 100 %, son independientes y muy anchos.<br>Motor F. |
| `droneCurveOn` | Filtro dibujado |  | Enciende el filtro dibujado: dibuja con el ratón cuánto suena cada frecuencia en el panel DRONE MAKER.<br>Motor F. |
| `fltOn` | Filtro |  | Enciende el filtro de cada voz. Apagado no gasta CPU. |
| `fltType` | Tipo | Lowpass · Highpass · Bandpass · Notch · Morph · DJ · Comb · Vowel · Armónico | Tipo de filtro.<br>Lowpass deja pasar los graves; Highpass, los agudos; Bandpass y Notch, una banda sí o no.<br>Morph pasa por todos; DJ va de grave a agudo; Comb y Vowel dan resonancias y vocales.<br>Armónico: realza o atenúa los armónicos de la nota tocada sin perder afinación ni cuerpo; también afina ruidos. |
| `fltSlope` | Pendiente | 12 dB · 24 dB | Pendiente: lo pronunciado del corte. 12 dB suave, 24 dB marcado. |
| `fltCircuit` | Circuito | Clean · OSR · MS2 · SMP · PRD | Circuito: el carácter del filtro. Clean es limpio; OSR, MS2, SMP y PRD añaden saturación y color analógico. |
| `fltFreq` | Frecuencia |  | Frecuencia de corte. Con Armónico, el centro de la zona que se trabaja. |
| `fltRes` | Resonancia |  | Resonancia: realce alrededor de la frecuencia de corte. Muy alta llega a silbar. |
| `fltDrive` | Drive |  | Drive: saturación a la entrada del filtro.<br>Con un Circuito distinto de Clean. |
| `fltMorph` | Morph/DJ |  | Morph/DJ: en Morph pasa entre tipos de filtro; en DJ, de grave a agudo; en Vowel, entre vocales; en Comb cambia el signo de la resonancia.<br>Con Armónico se llama Pares/impares: 0 % sólo los impares (hueco, de clarinete), 50 % todos, 100 % sólo los pares. |
| `fltKey` | Keytrack |  | Keytrack: el corte sigue a la nota tocada. A 100 %, sube una octava por cada octava. Evita que las notas agudas suenen apagadas. |
| `fltEnvAmt` | Env 2 → |  | Env 2 →: cuánto mueve ENV 2 el corte en cada nota, hacia arriba (+) o hacia abajo (-). |
| `fltFollow` | Follower |  | Follower: el propio volumen del sonido mueve el corte; los golpes lo abren (+) o lo cierran (-). |
| `fltFolAtk` | Fol. ataque |  | Fol. ataque: lo rápido que reacciona el Follower cuando el sonido sube.<br>Con Follower distinto de 0. |
| `fltFolRel` | Fol. release |  | Fol. release: lo rápido que vuelve el Follower cuando el sonido baja.<br>Con Follower distinto de 0. |
| `fltMix` | Dry/Wet |  | Dry/Wet: mezcla del sonido sin filtrar y filtrado. Por debajo del 100 % filtra en paralelo y conserva cuerpo. |
| `e2A` | Ataque |  | Ataque de ENV 2, la envolvente que mueve el filtro (Env 2 →) o lo que conectes en la MATRIZ. |
| `e2D` | Decay |  | Decay de ENV 2. |
| `e2S` | Sustain |  | Sustain de ENV 2. |
| `e2R` | Release |  | Release de ENV 2. |
| `lfo1Rate` | Velocidad |  | Velocidad del LFO, en hercios. Con Sync, la marca División. |
| `lfo1Sync` | Sync |  | Sync: el LFO sigue el tempo del proyecto y su velocidad la marca División. |
| `lfo1Div` | División | 1/32 · 1/16T · 1/16 · 1/8T · 1/8 · 1/4T · 1/4 · 1/2 · 1 comp · 2 comp · 4 comp | División: la duración de un ciclo del LFO con Sync encendido. |
| `lfo1Shape` | Forma | Seno · Triángulo · Sierra ↑ · Sierra ↓ · Cuadrada · S&H · Deriva | Forma de la onda. S&H: un valor al azar en cada ciclo. Deriva: un movimiento lento y aleatorio, distinto en cada nota, como un instrumento real o un analógico (con poca cantidad hacia Tono fino, da vida sin notarse). |
| `lfo1Retrig` | Retrig |  | Retrig: encendido, cada nota reinicia el LFO; apagado, todas siguen el mismo LFO, que no se detiene. |
| `lfo1Smooth` | Suavidad |  | Suavidad: redondea esquinas y saltos de la forma; en Deriva, quita el temblor rápido y deja la deriva lenta. A 0 %, la forma tal cual. |
| `lfo2Rate` | Velocidad |  | Velocidad del LFO, en hercios. Con Sync, la marca División. |
| `lfo2Sync` | Sync |  | Sync: el LFO sigue el tempo del proyecto y su velocidad la marca División. |
| `lfo2Div` | División | 1/32 · 1/16T · 1/16 · 1/8T · 1/8 · 1/4T · 1/4 · 1/2 · 1 comp · 2 comp · 4 comp | División: la duración de un ciclo del LFO con Sync encendido. |
| `lfo2Shape` | Forma | Seno · Triángulo · Sierra ↑ · Sierra ↓ · Cuadrada · S&H · Deriva | Forma de la onda. S&H: un valor al azar en cada ciclo. Deriva: un movimiento lento y aleatorio, distinto en cada nota, como un instrumento real o un analógico (con poca cantidad hacia Tono fino, da vida sin notarse). |
| `lfo2Retrig` | Retrig |  | Retrig: encendido, cada nota reinicia el LFO; apagado, todas siguen el mismo LFO, que no se detiene. |
| `lfo2Smooth` | Suavidad |  | Suavidad: redondea esquinas y saltos de la forma; en Deriva, quita el temblor rápido y deja la deriva lenta. A 0 %, la forma tal cual. |
| `lfo3Rate` | Velocidad |  | Velocidad del LFO, en hercios. Con Sync, la marca División. |
| `lfo3Sync` | Sync |  | Sync: el LFO sigue el tempo del proyecto y su velocidad la marca División. |
| `lfo3Div` | División | 1/32 · 1/16T · 1/16 · 1/8T · 1/8 · 1/4T · 1/4 · 1/2 · 1 comp · 2 comp · 4 comp | División: la duración de un ciclo del LFO con Sync encendido. |
| `lfo3Shape` | Forma | Seno · Triángulo · Sierra ↑ · Sierra ↓ · Cuadrada · S&H · Deriva | Forma de la onda. S&H: un valor al azar en cada ciclo. Deriva: un movimiento lento y aleatorio, distinto en cada nota, como un instrumento real o un analógico (con poca cantidad hacia Tono fino, da vida sin notarse). |
| `lfo3Retrig` | Retrig |  | Retrig: encendido, cada nota reinicia el LFO; apagado, todas siguen el mismo LFO, que no se detiene. |
| `lfo3Smooth` | Suavidad |  | Suavidad: redondea esquinas y saltos de la forma; en Deriva, quita el temblor rápido y deja la deriva lenta. A 0 %, la forma tal cual. |
| `macro1` | Macro 1 |  | Mando libre: conéctalo en la MATRIZ (o arrastra su número sobre un mando) para mover uno o varios destinos a la vez. Se automatiza desde el DAW. |
| `macro2` | Macro 2 |  | Mando libre: conéctalo en la MATRIZ (o arrastra su número sobre un mando) para mover uno o varios destinos a la vez. Se automatiza desde el DAW. |
| `macro3` | Macro 3 |  | Mando libre: conéctalo en la MATRIZ (o arrastra su número sobre un mando) para mover uno o varios destinos a la vez. Se automatiza desde el DAW. |
| `macro4` | Macro 4 |  | Mando libre: conéctalo en la MATRIZ (o arrastra su número sobre un mando) para mover uno o varios destinos a la vez. Se automatiza desde el DAW. |
| `m1Src` | Fuente | — · LFO 1 · LFO 2 · LFO 3 · Env 2 · Env Amp · Velocidad · Nota · Mod Wheel · Aftertouch · Macro 1 · Macro 2 · Macro 3 · Macro 4 · Aleatorio · Sidechain · Expresión | Fuente: lo que mueve. LFO 1-3, Env 2, Env Amp, Velocidad, Nota, Mod Wheel, Aftertouch, Macro 1-4, Aleatorio (un valor por nota), Sidechain (otra pista; sus ajustes, en el ⚙ junto a su ficha) o Expresión (el pedal). |
| `m1Dst` | Destino | — · Tono · Volumen · Frecuencia filtro · Resonancia · Drive filtro · Morph filtro · Inicio · Spray · Grano · Detune unison · Vel. LFO 1 · Vel. LFO 2 · Transitorio · Arco/aliento · Respiración · Tono fino · XY: X · XY: Y · Dry/Wet filtro · Env 2 → filtro · Vel. LFO 3 · Densidad granos · Pitch aleat. · Ancho granos · Movimiento · Mezcla gran. · Ruido (C) · Armónicos (F) · Tono/ruido (F) · Estéreo (F) · FX Main nivel · Envío Bus 1 · Envío Bus 2 · Nivel Bus 1 · Nivel Bus 2 · ARP Gate · ARP Swing · ARP Densidad · MASTER Amount · MASTER Character · Vida (A) · Forma grano (E) · Tono (D) · Ruido (D, F) | Destino: lo que se mueve. Spray, Grano y Transitorio no actúan en el motor A. Tono fino mueve la afinación ±100 cents, para derivas sutiles. Al final de la lista: Dry/Wet y Env 2 del filtro, velocidad del LFO 3, las texturas de los motores B a F (granos, Movimiento, Mezcla gran., Ruido, Armónicos, Tono/ruido, Estéreo), los niveles y envíos de FX, Gate, Swing y Densidad de ARP · SEQ, y Amount y Character del MASTER (estos últimos siguen a la nota más reciente). |
| `m1Amt` | Cantidad |  | Cantidad: cuánto mueve y en qué sentido, de -100 % a +100 %. A 0 no hace nada. |
| `m2Src` | Fuente | — · LFO 1 · LFO 2 · LFO 3 · Env 2 · Env Amp · Velocidad · Nota · Mod Wheel · Aftertouch · Macro 1 · Macro 2 · Macro 3 · Macro 4 · Aleatorio · Sidechain · Expresión | Fuente: lo que mueve. LFO 1-3, Env 2, Env Amp, Velocidad, Nota, Mod Wheel, Aftertouch, Macro 1-4, Aleatorio (un valor por nota), Sidechain (otra pista; sus ajustes, en el ⚙ junto a su ficha) o Expresión (el pedal). |
| `m2Dst` | Destino | — · Tono · Volumen · Frecuencia filtro · Resonancia · Drive filtro · Morph filtro · Inicio · Spray · Grano · Detune unison · Vel. LFO 1 · Vel. LFO 2 · Transitorio · Arco/aliento · Respiración · Tono fino · XY: X · XY: Y · Dry/Wet filtro · Env 2 → filtro · Vel. LFO 3 · Densidad granos · Pitch aleat. · Ancho granos · Movimiento · Mezcla gran. · Ruido (C) · Armónicos (F) · Tono/ruido (F) · Estéreo (F) · FX Main nivel · Envío Bus 1 · Envío Bus 2 · Nivel Bus 1 · Nivel Bus 2 · ARP Gate · ARP Swing · ARP Densidad · MASTER Amount · MASTER Character · Vida (A) · Forma grano (E) · Tono (D) · Ruido (D, F) | Destino: lo que se mueve. Spray, Grano y Transitorio no actúan en el motor A. Tono fino mueve la afinación ±100 cents, para derivas sutiles. Al final de la lista: Dry/Wet y Env 2 del filtro, velocidad del LFO 3, las texturas de los motores B a F (granos, Movimiento, Mezcla gran., Ruido, Armónicos, Tono/ruido, Estéreo), los niveles y envíos de FX, Gate, Swing y Densidad de ARP · SEQ, y Amount y Character del MASTER (estos últimos siguen a la nota más reciente). |
| `m2Amt` | Cantidad |  | Cantidad: cuánto mueve y en qué sentido, de -100 % a +100 %. A 0 no hace nada. |
| `m3Src` | Fuente | — · LFO 1 · LFO 2 · LFO 3 · Env 2 · Env Amp · Velocidad · Nota · Mod Wheel · Aftertouch · Macro 1 · Macro 2 · Macro 3 · Macro 4 · Aleatorio · Sidechain · Expresión | Fuente: lo que mueve. LFO 1-3, Env 2, Env Amp, Velocidad, Nota, Mod Wheel, Aftertouch, Macro 1-4, Aleatorio (un valor por nota), Sidechain (otra pista; sus ajustes, en el ⚙ junto a su ficha) o Expresión (el pedal). |
| `m3Dst` | Destino | — · Tono · Volumen · Frecuencia filtro · Resonancia · Drive filtro · Morph filtro · Inicio · Spray · Grano · Detune unison · Vel. LFO 1 · Vel. LFO 2 · Transitorio · Arco/aliento · Respiración · Tono fino · XY: X · XY: Y · Dry/Wet filtro · Env 2 → filtro · Vel. LFO 3 · Densidad granos · Pitch aleat. · Ancho granos · Movimiento · Mezcla gran. · Ruido (C) · Armónicos (F) · Tono/ruido (F) · Estéreo (F) · FX Main nivel · Envío Bus 1 · Envío Bus 2 · Nivel Bus 1 · Nivel Bus 2 · ARP Gate · ARP Swing · ARP Densidad · MASTER Amount · MASTER Character · Vida (A) · Forma grano (E) · Tono (D) · Ruido (D, F) | Destino: lo que se mueve. Spray, Grano y Transitorio no actúan en el motor A. Tono fino mueve la afinación ±100 cents, para derivas sutiles. Al final de la lista: Dry/Wet y Env 2 del filtro, velocidad del LFO 3, las texturas de los motores B a F (granos, Movimiento, Mezcla gran., Ruido, Armónicos, Tono/ruido, Estéreo), los niveles y envíos de FX, Gate, Swing y Densidad de ARP · SEQ, y Amount y Character del MASTER (estos últimos siguen a la nota más reciente). |
| `m3Amt` | Cantidad |  | Cantidad: cuánto mueve y en qué sentido, de -100 % a +100 %. A 0 no hace nada. |
| `m4Src` | Fuente | — · LFO 1 · LFO 2 · LFO 3 · Env 2 · Env Amp · Velocidad · Nota · Mod Wheel · Aftertouch · Macro 1 · Macro 2 · Macro 3 · Macro 4 · Aleatorio · Sidechain · Expresión | Fuente: lo que mueve. LFO 1-3, Env 2, Env Amp, Velocidad, Nota, Mod Wheel, Aftertouch, Macro 1-4, Aleatorio (un valor por nota), Sidechain (otra pista; sus ajustes, en el ⚙ junto a su ficha) o Expresión (el pedal). |
| `m4Dst` | Destino | — · Tono · Volumen · Frecuencia filtro · Resonancia · Drive filtro · Morph filtro · Inicio · Spray · Grano · Detune unison · Vel. LFO 1 · Vel. LFO 2 · Transitorio · Arco/aliento · Respiración · Tono fino · XY: X · XY: Y · Dry/Wet filtro · Env 2 → filtro · Vel. LFO 3 · Densidad granos · Pitch aleat. · Ancho granos · Movimiento · Mezcla gran. · Ruido (C) · Armónicos (F) · Tono/ruido (F) · Estéreo (F) · FX Main nivel · Envío Bus 1 · Envío Bus 2 · Nivel Bus 1 · Nivel Bus 2 · ARP Gate · ARP Swing · ARP Densidad · MASTER Amount · MASTER Character · Vida (A) · Forma grano (E) · Tono (D) · Ruido (D, F) | Destino: lo que se mueve. Spray, Grano y Transitorio no actúan en el motor A. Tono fino mueve la afinación ±100 cents, para derivas sutiles. Al final de la lista: Dry/Wet y Env 2 del filtro, velocidad del LFO 3, las texturas de los motores B a F (granos, Movimiento, Mezcla gran., Ruido, Armónicos, Tono/ruido, Estéreo), los niveles y envíos de FX, Gate, Swing y Densidad de ARP · SEQ, y Amount y Character del MASTER (estos últimos siguen a la nota más reciente). |
| `m4Amt` | Cantidad |  | Cantidad: cuánto mueve y en qué sentido, de -100 % a +100 %. A 0 no hace nada. |
| `m5Src` | Fuente | — · LFO 1 · LFO 2 · LFO 3 · Env 2 · Env Amp · Velocidad · Nota · Mod Wheel · Aftertouch · Macro 1 · Macro 2 · Macro 3 · Macro 4 · Aleatorio · Sidechain · Expresión | Fuente: lo que mueve. LFO 1-3, Env 2, Env Amp, Velocidad, Nota, Mod Wheel, Aftertouch, Macro 1-4, Aleatorio (un valor por nota), Sidechain (otra pista; sus ajustes, en el ⚙ junto a su ficha) o Expresión (el pedal). |
| `m5Dst` | Destino | — · Tono · Volumen · Frecuencia filtro · Resonancia · Drive filtro · Morph filtro · Inicio · Spray · Grano · Detune unison · Vel. LFO 1 · Vel. LFO 2 · Transitorio · Arco/aliento · Respiración · Tono fino · XY: X · XY: Y · Dry/Wet filtro · Env 2 → filtro · Vel. LFO 3 · Densidad granos · Pitch aleat. · Ancho granos · Movimiento · Mezcla gran. · Ruido (C) · Armónicos (F) · Tono/ruido (F) · Estéreo (F) · FX Main nivel · Envío Bus 1 · Envío Bus 2 · Nivel Bus 1 · Nivel Bus 2 · ARP Gate · ARP Swing · ARP Densidad · MASTER Amount · MASTER Character · Vida (A) · Forma grano (E) · Tono (D) · Ruido (D, F) | Destino: lo que se mueve. Spray, Grano y Transitorio no actúan en el motor A. Tono fino mueve la afinación ±100 cents, para derivas sutiles. Al final de la lista: Dry/Wet y Env 2 del filtro, velocidad del LFO 3, las texturas de los motores B a F (granos, Movimiento, Mezcla gran., Ruido, Armónicos, Tono/ruido, Estéreo), los niveles y envíos de FX, Gate, Swing y Densidad de ARP · SEQ, y Amount y Character del MASTER (estos últimos siguen a la nota más reciente). |
| `m5Amt` | Cantidad |  | Cantidad: cuánto mueve y en qué sentido, de -100 % a +100 %. A 0 no hace nada. |
| `m6Src` | Fuente | — · LFO 1 · LFO 2 · LFO 3 · Env 2 · Env Amp · Velocidad · Nota · Mod Wheel · Aftertouch · Macro 1 · Macro 2 · Macro 3 · Macro 4 · Aleatorio · Sidechain · Expresión | Fuente: lo que mueve. LFO 1-3, Env 2, Env Amp, Velocidad, Nota, Mod Wheel, Aftertouch, Macro 1-4, Aleatorio (un valor por nota), Sidechain (otra pista; sus ajustes, en el ⚙ junto a su ficha) o Expresión (el pedal). |
| `m6Dst` | Destino | — · Tono · Volumen · Frecuencia filtro · Resonancia · Drive filtro · Morph filtro · Inicio · Spray · Grano · Detune unison · Vel. LFO 1 · Vel. LFO 2 · Transitorio · Arco/aliento · Respiración · Tono fino · XY: X · XY: Y · Dry/Wet filtro · Env 2 → filtro · Vel. LFO 3 · Densidad granos · Pitch aleat. · Ancho granos · Movimiento · Mezcla gran. · Ruido (C) · Armónicos (F) · Tono/ruido (F) · Estéreo (F) · FX Main nivel · Envío Bus 1 · Envío Bus 2 · Nivel Bus 1 · Nivel Bus 2 · ARP Gate · ARP Swing · ARP Densidad · MASTER Amount · MASTER Character · Vida (A) · Forma grano (E) · Tono (D) · Ruido (D, F) | Destino: lo que se mueve. Spray, Grano y Transitorio no actúan en el motor A. Tono fino mueve la afinación ±100 cents, para derivas sutiles. Al final de la lista: Dry/Wet y Env 2 del filtro, velocidad del LFO 3, las texturas de los motores B a F (granos, Movimiento, Mezcla gran., Ruido, Armónicos, Tono/ruido, Estéreo), los niveles y envíos de FX, Gate, Swing y Densidad de ARP · SEQ, y Amount y Character del MASTER (estos últimos siguen a la nota más reciente). |
| `m6Amt` | Cantidad |  | Cantidad: cuánto mueve y en qué sentido, de -100 % a +100 %. A 0 no hace nada. |
| `m7Src` | Fuente | — · LFO 1 · LFO 2 · LFO 3 · Env 2 · Env Amp · Velocidad · Nota · Mod Wheel · Aftertouch · Macro 1 · Macro 2 · Macro 3 · Macro 4 · Aleatorio · Sidechain · Expresión | Fuente: lo que mueve. LFO 1-3, Env 2, Env Amp, Velocidad, Nota, Mod Wheel, Aftertouch, Macro 1-4, Aleatorio (un valor por nota), Sidechain (otra pista; sus ajustes, en el ⚙ junto a su ficha) o Expresión (el pedal). |
| `m7Dst` | Destino | — · Tono · Volumen · Frecuencia filtro · Resonancia · Drive filtro · Morph filtro · Inicio · Spray · Grano · Detune unison · Vel. LFO 1 · Vel. LFO 2 · Transitorio · Arco/aliento · Respiración · Tono fino · XY: X · XY: Y · Dry/Wet filtro · Env 2 → filtro · Vel. LFO 3 · Densidad granos · Pitch aleat. · Ancho granos · Movimiento · Mezcla gran. · Ruido (C) · Armónicos (F) · Tono/ruido (F) · Estéreo (F) · FX Main nivel · Envío Bus 1 · Envío Bus 2 · Nivel Bus 1 · Nivel Bus 2 · ARP Gate · ARP Swing · ARP Densidad · MASTER Amount · MASTER Character · Vida (A) · Forma grano (E) · Tono (D) · Ruido (D, F) | Destino: lo que se mueve. Spray, Grano y Transitorio no actúan en el motor A. Tono fino mueve la afinación ±100 cents, para derivas sutiles. Al final de la lista: Dry/Wet y Env 2 del filtro, velocidad del LFO 3, las texturas de los motores B a F (granos, Movimiento, Mezcla gran., Ruido, Armónicos, Tono/ruido, Estéreo), los niveles y envíos de FX, Gate, Swing y Densidad de ARP · SEQ, y Amount y Character del MASTER (estos últimos siguen a la nota más reciente). |
| `m7Amt` | Cantidad |  | Cantidad: cuánto mueve y en qué sentido, de -100 % a +100 %. A 0 no hace nada. |
| `m8Src` | Fuente | — · LFO 1 · LFO 2 · LFO 3 · Env 2 · Env Amp · Velocidad · Nota · Mod Wheel · Aftertouch · Macro 1 · Macro 2 · Macro 3 · Macro 4 · Aleatorio · Sidechain · Expresión | Fuente: lo que mueve. LFO 1-3, Env 2, Env Amp, Velocidad, Nota, Mod Wheel, Aftertouch, Macro 1-4, Aleatorio (un valor por nota), Sidechain (otra pista; sus ajustes, en el ⚙ junto a su ficha) o Expresión (el pedal). |
| `m8Dst` | Destino | — · Tono · Volumen · Frecuencia filtro · Resonancia · Drive filtro · Morph filtro · Inicio · Spray · Grano · Detune unison · Vel. LFO 1 · Vel. LFO 2 · Transitorio · Arco/aliento · Respiración · Tono fino · XY: X · XY: Y · Dry/Wet filtro · Env 2 → filtro · Vel. LFO 3 · Densidad granos · Pitch aleat. · Ancho granos · Movimiento · Mezcla gran. · Ruido (C) · Armónicos (F) · Tono/ruido (F) · Estéreo (F) · FX Main nivel · Envío Bus 1 · Envío Bus 2 · Nivel Bus 1 · Nivel Bus 2 · ARP Gate · ARP Swing · ARP Densidad · MASTER Amount · MASTER Character · Vida (A) · Forma grano (E) · Tono (D) · Ruido (D, F) | Destino: lo que se mueve. Spray, Grano y Transitorio no actúan en el motor A. Tono fino mueve la afinación ±100 cents, para derivas sutiles. Al final de la lista: Dry/Wet y Env 2 del filtro, velocidad del LFO 3, las texturas de los motores B a F (granos, Movimiento, Mezcla gran., Ruido, Armónicos, Tono/ruido, Estéreo), los niveles y envíos de FX, Gate, Swing y Densidad de ARP · SEQ, y Amount y Character del MASTER (estos últimos siguen a la nota más reciente). |
| `m8Amt` | Cantidad |  | Cantidad: cuánto mueve y en qué sentido, de -100 % a +100 %. A 0 no hace nada. |
| `fxMainLevel` | Main nivel |  | Nivel de la señal que entra en la cadena MAIN. |
| `fxBus1Send` | Envío Bus 1 |  | Envío: cuánta señal va en paralelo al BUS 1. |
| `fxBus2Send` | Envío Bus 2 |  | Envío: cuánta señal va en paralelo al BUS 2. |
| `fxBus1Level` | Nivel Bus 1 |  | Nivel de salida del BUS 1. |
| `fxBus2Level` | Nivel Bus 2 |  | Nivel de salida del BUS 2. |
| `fxBus1ToMain` | Bus 1 → Main |  | → Main: la salida del BUS 1 pasa después por la cadena MAIN en vez de ir directa a la salida. |
| `fxBus2ToMain` | Bus 2 → Main |  | → Main: la salida del BUS 2 pasa después por la cadena MAIN en vez de ir directa a la salida. |
| `monoBass` | Graves mono |  | Graves mono: por debajo de esta frecuencia el sonido sale en mono, para que los graves suenen sólidos y no se cancelen en mono. 0 lo desactiva. |
| `grainFade` | Fundido gran. |  | Cuánto tarda la nota en pasar del sample a su parte sostenida (Loop, Granular o Freeze), con un fundido de potencia constante.<br>Motores B y D. |
| `grainBlend` | Mezcla gran. |  | Cuánta parte sostenida hay al final de ese fundido. Por debajo del 100 % sigue sonando también el sample.<br>Motores B y D. |
| `playMode` | Reproducción | One shot · Loop | ONE SHOT: el sample suena como una nota, con el motor elegido.<br>LOOP: el sample suena como un loop a tempo (Normal) o cortado en trozos, uno por tecla (Slice). Al cargar un sample se elige solo cuando está claro que es un loop. |
| `loopWarp` | Warp loop |  | Warp: el tempo marca la duración y la tecla marca el tono, cada uno por su lado. Apagado, como un sampler clásico: más agudo, más rápido. |
| `loopSync` | Tempo del host |  | Tempo DAW: el loop se estira o se encoge para seguir el tempo del proyecto. Apagado, conserva su tempo original.<br>Con Warp encendido. |
| `loopBeats` | Duración | Auto · 1 tiempo · 2 tiempos · 3 tiempos · 1 compás · 6 tiempos · 2 compases · 3 compases · 4 compases · 6 compases · 8 compases · 12 compases · 16 compases | Duración musical del loop. Auto usa la detectada (por el nombre, la duración o el ritmo). Corrígela si el loop va al doble o a la mitad de tempo. |
| `loopAlgo` | Calidad | Auto · Beats · Complex · Complex Pro · Rubber Band | Calidad: cómo se estira el loop con Warp (en su tono y tempo originales suena igual con todas).<br>Auto: Beats si es rítmico, Complex si no.<br>Beats: cada golpe intacto en su sitio. Baterías.<br>Complex: melodías, acordes y mezclas, con poca CPU.<br>Complex Pro: conserva los formantes al transponer (voces); en bajos, mejor Complex.<br>Rubber Band: más pegada en golpes y guitarras; tarda un segundo o dos en prepararse y mientras suena Complex. |
| `loopKind` | Modo loop | Normal · Slice | Normal: el loop entero en bucle, ajustado al tempo; las teclas sólo cambian su tono (Do3 = tono original).<br>Slice: el loop cortado en trozos; cada tecla desde Primera nota toca uno, a su velocidad original. |
| `loopBpm` | BPM original |  | BPM original del loop. En 0 (Auto) usa el detectado. Escríbelo si el loop no sigue bien el tempo del proyecto. |
| `sliceBy` | Cortes | Transitorios · Rejilla · MANUAL | Cortes: dónde se corta el loop en Slice.<br>Transitorios: en cada golpe detectado (Sensibilidad decide cuántos).<br>Rejilla: en partes iguales (División).<br>MANUAL: tus marcadores (doble clic en la onda añade o quita; arrastra para mover). |
| `sliceDivision` | División | 1 compás · 1/2 · 1/4 · 1/8 · 1/16 · 1/32 | Tamaño de cada trozo con Cortes en Rejilla: 1/16 da cuatro trozos por tiempo. Cada corte se adelanta al golpe más cercano para no partir un ataque. |
| `sliceSensitivity` | Sensibilidad |  | Más alto corta también en los golpes suaves (más trozos); más bajo, sólo en los fuertes.<br>Con Cortes en Transitorios. |
| `sliceStart` | Primera nota |  | La tecla del primer trozo (Do3 de serie); los siguientes van en las teclas de arriba.<br>LOOP Slice. |
| `loopPlay` | Play con el host |  | Play: el loop suena con el Play del DAW, alineado al compás, y se para con él; las teclas sólo cambian su tono. Sin Warp o sin «Tempo del host», va a su propia velocidad. Apagado, suena mientras mantienes una tecla.<br>LOOP Normal. |
| `sliceThru` | Thru |  | Thru: cada tecla toca desde su trozo hasta el final del sample, en vez de parar en el corte siguiente.<br>LOOP Slice. |
| `sliceFade` | Fundido |  | Fundido antes del final de cada trozo, para que un corte en mitad de un sonido no haga clic. 2 ms no se oye; súbelo si oyes un clic al final de los trozos largos.<br>LOOP Slice. |
| `loopHitEnv` | Por golpe |  | Por golpe: la ENVOLVENTE, ENV 2 y TIMBRE vuelven a empezar en cada golpe del loop (Normal) o en cada trozo (Slice), así dan forma a cada golpe en vez de al loop entero. Los golpes son los cortes que marca Sensibilidad. |
| `mechPerHit` | Mecanismo por golpe |  | Por golpe: Mecanismo da su golpe de tecla en cada golpe del loop, más fuerte en los fuertes. Apagado, sólo al pulsar y soltar la tecla.<br>En LOOP con Por golpe. |
| `loopWinLen` | Ventana | Completo · 4 comp. · 2 comp. · 1 comp. · 1/2 · 1/4. · 1/4 · 1/4T · 1/8. · 1/8 · 1/8T · 1/16 · 1/16T · 1/32 | Ventana: toca sólo una parte del loop, de 1/32 a 4 compases, en bucle y a tempo. Completo: el loop entero. Arrastra la ventana sobre la forma de onda para moverla; en el editor (Editar, en SONIDO), sus bordes son INICIO y FINAL.<br>LOOP Normal. |
| `loopWinPos` | Posición |  | Dónde empieza la Ventana, en tiempos desde el principio del loop. Al arrastrarla se pega a semicorcheas (Alt: libre).<br>LOOP Normal, con una Ventana elegida. |
| `keySource` | Tonalidad de | MANUAL · Sample · MIDI · Audio externo | De dónde sale la tonalidad que siguen CHD, el arpegiador, el secuenciador y Ajustar a la escala.<br>MANUAL: la que elijas. Sample: la del sample (por su nombre o por su sonido). MIDI: la de las notas que tocas. Audio externo: la de la pista que llega por la entrada lateral (unos 20 s de música).<br>Una estimación de menos del 60 % de confianza no se aplica: con Fijar la pasas a MANUAL.<br>Con SYNC DAW encendido y el dispositivo MASTER LINK en cualquier pista de Ableton Live (o REANIMA Link delante de Reanima), manda la escala de Live. |
| `keyRoot` | Tónica | Do · Do# · Re · Re# · Mi · Fa · Fa# · Sol · Sol# · La · La# · Si | Tónica de la tonalidad.<br>Con Tonalidad de: MANUAL. |
| `keyScale` | Escala | Mayor · Menor · Dórica · Frigia · Lidia · Mixolidia · Locria · Menor armónica · Menor melódica · Pentatónica mayor · Pentatónica menor · Blues menor · Blues mayor · Mayor armónica · Frigia dominante · Lidia dominante · Alterada · Lidia aumentada · Dórica #4 · Locria natural 2 · Mixolidia b6 · Doble armónica · Húngara menor · Húngara mayor · Napolitana menor · Napolitana mayor · Enigmática · Persa · Árabe · Tonos enteros · Disminuida (tono-semitono) · Disminuida (semitono-tono) · Aumentada · Bebop dominante · Bebop mayor · Hirajoshi · In-sen · Iwato · Kumoi · Pelog · Egipcia · Prometeo · Cromática | Escala de la tonalidad (43: mayor, menor, modos, menores armónica y melódica, pentatónicas, blues, bebop, escalas de Europa del Este, Oriente Medio y Japón, simétricas y cromática). Lo que genera el ARP · SEQ queda dentro de ella.<br>Con Tonalidad de: MANUAL (las estimadas son mayor o menor). |
| `arpOn` | Arp/Seq |  | Arp/Seq: enciende el arpegiador o el secuenciador. Las teclas ya no suenan tal cual: los pasos tocan notas con ellas, a ritmo. |
| `arpMode` | Modo | Arp · Seq | Arp: cada paso toca la siguiente nota del acorde que mantienes.<br>Seq: cada paso toca la nota de su carril NOTA, en grados de la tonalidad contados desde la tecla pulsada (la tecla transporta la frase). Con CHD encendido, cada paso toca el acorde entero, movido por sus grados. |
| `arpStyle` | Estilo | Arriba · Abajo · Arriba y abajo · Abajo y arriba · Como tocas · Aleatorio · Acorde | Estilo: el orden del arpegio (arriba, abajo, arriba y abajo, abajo y arriba, como tocas, aleatorio, o el acorde entero en cada paso).<br>Modo Arp. |
| `seqDir` | Dirección | Adelante · Atrás · Péndulo · Aleatoria | Dirección: cómo recorre Seq sus carriles: adelante, atrás, de ida y vuelta (Péndulo) o al azar.<br>Modo Seq. |
| `arpRate` | Ritmo | 1/1 · 1/2 · 1/4. · 1/4 · 1/4T · 1/8. · 1/8 · 1/8T · 1/16. · 1/16 · 1/16T · 1/32 | Ritmo: la duración de cada paso (1/16 = semicorchea; el punto alarga la mitad, T = tresillo). |
| `arpOctaves` | Octavas |  | Octavas: el acorde se repite en esta cantidad de octavas hacia arriba. Los pasos que pasarían de la nota más aguda del MIDI (la 127) quedan en silencio. El arpegio toma hasta 16 teclas a la vez.<br>Modo Arp. |
| `arpSwing` | Swing |  | Swing: retrasa los pasos pares; 0 % recto, 100 % tresillo (shuffle). |
| `arpGate` | Gate |  | Gate: alarga o acorta todas las notas a la vez, sobre el GATE de cada paso. Más de 100 % une cada nota con la siguiente. |
| `arpLatch` | Latch |  | Latch: las notas siguen sonando al soltar las teclas, hasta que pulses otro acorde. |
| `arpSync` | Tempo | DAW · Propio | Tempo: DAW sigue el tempo del proyecto (y sus compases con el transporte en marcha). Propio usa BPM propio y empieza al pulsar. |
| `arpBpm` | BPM propio |  | BPM propio: el tempo con Tempo en Propio. |
| `arpDensity` | Densidad |  | Densidad: cuántos pasos suenan, sin cambiar tu dibujo. En el centro, los pasos tal como están. A la izquierda se van quitando, los débiles primero, hasta dejar el más fuerte; a la derecha se añaden, los fuertes primero, hasta que suenan todos.<br>Se puede automatizar. |
| `grainCoherent` | Coherente |  | Coloca los granos a un número entero de periodos de la nota, para que se sumen en fase: la nota suena entera y limpia (un bajo deja de sonar a ruido) a cambio de menos nube. Necesita un sample con nota; no afecta a los granos con Pitch aleat. o Al revés. Al cargar un sample con una nota clara se enciende solo.<br>Motor E. |
| `fltHarmGain` | Realce |  | Realce: cuánto suben (+) o bajan (-) los armónicos de la nota dentro de la Región. La fundamental nunca baja y el volumen se mantiene.<br>Filtro Armónico. |
| `fltHarmRegion` | Región |  | Región: anchura de la zona que se trabaja, en octavas alrededor de Frecuencia. Estrecha toca un grupo de armónicos (un formante); ancha, todos.<br>Filtro Armónico. |
| `sustainMotion` | Movimiento |  | La nota mantenida cambia de color como lo hacía el sample en ese momento (un piano que se oscurece, una cuerda que se abre) en vez de quedarse en un color fijo. Sólo cambia el timbre, nunca el volumen. A 0, color fijo.<br>Motores B y D, con Sustain Sostenido. |
| `scSens` | Sensibilidad |  | Sensibilidad: sube o baja la señal lateral antes de seguirla. Con una pista floja, súbela; si la fuente se queda en 100 %, bájala. |
| `scAttack` | Ataque |  | Ataque: lo rápido que sube la fuente Sidechain cuando sube la señal lateral. |
| `scRelease` | Release |  | Release: lo rápido que baja la fuente Sidechain cuando baja la señal lateral. |
| `scResponse` | Respuesta | Nivel · Graves · Medios · Agudos · Brillo | Respuesta: qué sigue la fuente Sidechain. Nivel: el volumen de la pista lateral. Graves, Medios, Agudos: sólo esa zona (un bombo, una voz, unos platos). Brillo: lo brillante que es, sea cual sea su volumen. |
| `droneFollow` | Seguir |  | Seguir: el color del drone cambia como cambiaba el del sample (un piano que se oscurece, una voz que abre y cierra), despacio, para que respire sin perder la calma. Se suma al filtro dibujado. A 0, color fijo.<br>Motor F. |
| `velAttack` | Vel → Ataque |  | Vel → Atq (velocidad al ataque): cuanto más suave tocas, más tarda la nota en subir (hasta cuatro veces el Ataque). Para cuerdas y vientos que entran despacio. A 0 no cambia nada. |
| `grainSync` | Ritmo | Libre · 1/4 · 1/8 · 1/8T · 1/16 · 1/16T · 1/32 | Ritmo: los granos nacen a tempo del DAW (1/4, 1/8, tresillos...) en lugar de según la Densidad. Libre: según la Densidad, con algo de azar.<br>Motor E. |
| `mstValveOn` | Válvula |  | Enciende la válvula de MASTER (también con clic en su dibujo). Entra y sale con un fundido de 30 ms, sin clics; apagada, el sonido pasa limpio. |
| `mstAmount` | Amount |  | Amount: cuánta válvula (armónicos, cuerpo, picos redondeados). Hasta un tercio es sutil; al máximo se nota sin llegar a distorsión dura. Actúa más cuanto más alto entra el sonido. En SALIDA es la franja de color bajo «Válvula» (doble clic: 22 %). |
| `mstCharacter` | Character |  | Character: el color de la válvula, con el mismo volumen. Transparent: limpia. Warm: cálida y redonda. Body: además empuja los graves, más cuerpo abajo. |
| `mstOutput` | Output |  | Output: ganancia después de la válvula y antes del limitador. 0 dB no cambia nada. |
| `mstLimiter` | Limitador | Apagado · LIMITER · DIRECT | Limitador: Apagado, LIMITER (True Peak) o DIRECT (uno u otro, nunca los dos). LIMITER: ningún pico, tampoco entre muestras, pasa del Techo; mira 1,5 ms por delante y baja el volumen con suavidad. DIRECT: todo el MASTER rápido para tocar en vivo, la salida se retrasa cerca de 1 ms en vez de 3 ms (el limitador mira 0,75 ms por delante y la válvula pasa a fase mínima). El host compensa el cambio solo. |
| `mstCeiling` | Techo |  | Techo: lo más alto que sale, en dBTP (pico real). -1 dBTP evita recortes al convertir a MP3, AAC o streaming. |
| `keySnap` | Ajustar a la escala |  | Ajustar a la escala: con el ARP · SEQ apagado, las notas que tocas fuera de la escala suenan como la nota de la escala más cercana. Para improvisar sin notas falsas.<br>Con CHD encendido, ajusta las teclas antes de hacer el acorde (las notas propias del acorde no se mueven).<br>No actúa con Tonalidad de: MIDI (salvo con la tonalidad de Live, por SYNC DAW). |
| `exprCC` | CC de expresión | CC11 · CC4 · CC7 · CC1 · CC2 | El controlador con el que llega la expresión: CC11 (lo habitual), CC4 o CC7 para un pedal, CC1 para la rueda de modulación o CC2 para un controlador de soplo. La expresión baja el volumen y el brillo antes de los efectos (sus colas siguen) y es una fuente de la MATRIZ.<br>Con CC1 o CC2, la rueda o el soplo pasan a ser sólo expresión (dejan el vibrato y el aftertouch); abajo del todo, no suena.<br>Aparte, el CC74 (el timbre de MPE, que algunos teclados mandan con un mando giratorio) aclara u oscurece siempre las notas: en 64, como son. Vuelve solo al centro al abrir un proyecto o un preset. |
| `mstCircuit` | Circuito | Suave · Intenso · Denso | Circuito de la válvula. Suave: cálida y discreta. Intenso: más armónicos, cuerpo y densidad con los mismos Amount y Character; respeta los ataques. Denso: dos etapas en serie y una vía saturada en paralelo (con Color): pegado y lleno, entre los dos. |
| `mstColour` | Color | Graves · Plano · Agudos | Color de Denso: qué parte del sonido satura su vía paralela. Graves: el bajo engorda. Plano: todo. Agudos: brillo y aire arriba. Sólo actúa con el circuito Denso. |
| `stepFxOn` | STEP FX |  | Enciende STEP FX: tres carriles de pasos que mueven efectos (filtros, volumen, panorama, color, modulación, repeticiones, ecos y reverb) sobre la suma de las voces, después de los FX y antes del MASTER. |
| `stepFxStart` | Inicio | Transporte · Cada nota · Libre | Desde dónde cuentan los pasos. Transporte: los compases de la canción (con el DAW parado, como Libre). Cada nota: vuelven al primer paso con cada nota que tocas. Libre: un reloj propio que no se reinicia. |
| `secFilterMod` | MOVIMIENTO |  | Enciende o apaga MOVIMIENTO (el interruptor de su pestaña): apagado, el filtro no actúa y ENV 2, los LFO y las macros no modulan nada; la MATRIZ tiene su propio interruptor. Sale y entra con un fundido corto, sin clics. |
| `secMatrix` | MATRIZ |  | Enciende o apaga la MATRIZ entera: apagada, ninguna fila modula nada. Sale y entra con un fundido corto, sin clics. |
| `secFx` | FX |  | Enciende o apaga FX (el interruptor de su pestaña: la cadena Main y los dos buses): apagado, el sonido pasa limpio al STEP FX y al MASTER. Cruza con un fundido corto, sin clics. |
| `stepFxX` | XY: X |  | El pad XY de STEP FX, de izquierda a derecha: mueve los dos destinos que elijas para X (la Profundidad, el Deslizar o el Swing de un carril, o la Mezcla de todo STEP FX). |
| `stepFxY` | XY: Y |  | El pad XY de STEP FX, de abajo arriba: mueve los dos destinos que elijas para Y (la Profundidad, el Deslizar o el Swing de un carril, o la Mezcla de todo STEP FX). |
| `chdOn` | CHD |  | CHD: cada tecla toca un acorde entero. Desde Do3 las teclas blancas son los grados de la tonalidad en uso (Do3 = I, Re3 = II... Do4 = I una octava más arriba); las negras no suenan. Si2 cambia los botones entre Hold y Latch. De Do2 a La#2, blancas y negras, están los once botones: Mayor, Menor, Sus2, Sus4, Dis, 6, 7, maj7, 9, 11 y 13; al pulsarlos se encienden en el panel y en el teclado de CHD. Las teclas por debajo de Do2 no suenan.<br>Con varias teclas manda la última; al soltarla vuelve la anterior que sigue pulsada.<br>Al cambiar de acorde, las notas que comparten siguen sonando y sólo empiezan las nuevas. |
| `chdMode` | Modo | Tonalidad · Fijo | Tonalidad: el acorde del grado de la tecla en la tonalidad en uso (Re en Do mayor: Re menor). Una tecla fuera de la escala toca un acorde prestado de un modo de la misma tónica (Lab en Do mayor viene de Do menor).<br>Fijo: todas las teclas tocan el tipo elegido. |
| `chdType` | Tipo | Auto · Mayor · Menor · Sus2 · Sus4 · Dis | Tipo: Auto deja que la tonalidad decida (en Fijo, Auto es Mayor). Mayor, Menor, Sus2, Sus4 o Dis fuerzan ese acorde en cualquier tecla. |
| `chd6` | 6 |  | 6: añade la sexta (en Tonalidad, la de la escala). |
| `chd7` | 7 |  | 7: añade la séptima (en Tonalidad, la de la escala: la 7 de Sol en Do mayor es Fa; en Fijo, la menor). |
| `chdMaj7` | maj7 |  | maj7: añade la séptima mayor. |
| `chd9` | 9 |  | 9: añade la novena (en Tonalidad, la de la escala). |
| `chd11` | 11 |  | 11: añade la oncena (en Tonalidad, la de la escala). |
| `chd13` | 13 |  | 13: añade la trecena (en Tonalidad, la de la escala). |
| `chdVoicing` | Voicing |  | Voicing: cada paso hacia arriba sube una octava la nota más grave; hacia abajo baja la más aguda. Recorre las inversiones del acorde por el registro. |
| `chdLead` | Conducción suave |  | Conducción suave: de los voicings cercanos al elegido, toca el que menos mueve las notas desde el acorde anterior. |
| `chdBass` | Bajo | Sin bajo · Fundamental · Quinta · Inversión | Bajo: añade una nota grave bajo el acorde: la fundamental, la quinta o la nota más grave del acorde (Inversión). |
| `chdBassOct` | Octava del bajo | -1 oct · -2 oct | Octava del bajo: una o dos octavas por debajo del acorde. |
| `chdStrum` | Rasgueo |  | Rasgueo: las notas nuevas del acorde empiezan una tras otra, separadas este tiempo, como en una guitarra. A 0 ms, a la vez. |
| `chdStrumDir` | Dirección | Arriba · Abajo | Dirección del rasgueo: de la nota más grave a la más aguda (Arriba) o al revés (Abajo). |
| `chdHumanize` | Humanizar |  | Humanizar: pequeños cambios de tiempo y de fuerza en cada nota del acorde, para que no suene a máquina. |
| `chdPerStep` | Acordes por paso |  | Acordes por paso: con el ARP · SEQ encendido, CHD va después: cada paso toca un acorde (la tecla elige la nota del paso y CHD la convierte en acorde).<br>Apagado, CHD va antes: el ARP · SEQ arpegia o secuencia el acorde de CHD. |
| `chdButtons` | Botones del teclado | Hold · Latch | Botones del teclado (Do2 a La#2): Hold, el botón actúa mientras mantienes la tecla y al soltarla vuelve lo de antes (con varios tipos pulsados manda el último). Latch, cada pulsación enciende o apaga el botón y se queda así, como un clic en el panel. Con CHD encendido, Si2 en el teclado cambia de uno a otro. |
| `chdOctave` | Octava |  | Octava: sube o baja el acorde entero (con su bajo) de una a tres octavas. La nota sigue siendo el mismo grado de la tonalidad; cambia al momento también el acorde que suena. El teclado de CHD lo sigue mostrando donde lo tocas, en la zona de los grados. |
| `secChdSeq` | GENERADOR |  | Enciende o apaga GENERADOR (el interruptor de su pestaña): apagado, CHD y el arpegiador o secuenciador no actúan y las teclas suenan tal cual (sus propios botones no cambian). El teclado bajo la ventana no depende de él: lo abre y lo cierra el botón del teclado, junto a Deshacer. |
| `m9Src` | Fuente | — · LFO 1 · LFO 2 · LFO 3 · Env 2 · Env Amp · Velocidad · Nota · Mod Wheel · Aftertouch · Macro 1 · Macro 2 · Macro 3 · Macro 4 · Aleatorio · Sidechain · Expresión | Fuente: lo que mueve. LFO 1-3, Env 2, Env Amp, Velocidad, Nota, Mod Wheel, Aftertouch, Macro 1-4, Aleatorio (un valor por nota), Sidechain (otra pista; sus ajustes, en el ⚙ junto a su ficha) o Expresión (el pedal). |
| `m9Dst` | Destino | — · Tono · Volumen · Frecuencia filtro · Resonancia · Drive filtro · Morph filtro · Inicio · Spray · Grano · Detune unison · Vel. LFO 1 · Vel. LFO 2 · Transitorio · Arco/aliento · Respiración · Tono fino · XY: X · XY: Y · Dry/Wet filtro · Env 2 → filtro · Vel. LFO 3 · Densidad granos · Pitch aleat. · Ancho granos · Movimiento · Mezcla gran. · Ruido (C) · Armónicos (F) · Tono/ruido (F) · Estéreo (F) · FX Main nivel · Envío Bus 1 · Envío Bus 2 · Nivel Bus 1 · Nivel Bus 2 · ARP Gate · ARP Swing · ARP Densidad · MASTER Amount · MASTER Character · Vida (A) · Forma grano (E) · Tono (D) · Ruido (D, F) | Destino: lo que se mueve. Spray, Grano y Transitorio no actúan en el motor A. Tono fino mueve la afinación ±100 cents, para derivas sutiles. Al final de la lista: Dry/Wet y Env 2 del filtro, velocidad del LFO 3, las texturas de los motores B a F (granos, Movimiento, Mezcla gran., Ruido, Armónicos, Tono/ruido, Estéreo), los niveles y envíos de FX, Gate, Swing y Densidad de ARP · SEQ, y Amount y Character del MASTER (estos últimos siguen a la nota más reciente). |
| `m9Amt` | Cantidad |  | Cantidad: cuánto mueve y en qué sentido, de -100 % a +100 %. A 0 no hace nada. |
| `m10Src` | Fuente | — · LFO 1 · LFO 2 · LFO 3 · Env 2 · Env Amp · Velocidad · Nota · Mod Wheel · Aftertouch · Macro 1 · Macro 2 · Macro 3 · Macro 4 · Aleatorio · Sidechain · Expresión | Fuente: lo que mueve. LFO 1-3, Env 2, Env Amp, Velocidad, Nota, Mod Wheel, Aftertouch, Macro 1-4, Aleatorio (un valor por nota), Sidechain (otra pista; sus ajustes, en el ⚙ junto a su ficha) o Expresión (el pedal). |
| `m10Dst` | Destino | — · Tono · Volumen · Frecuencia filtro · Resonancia · Drive filtro · Morph filtro · Inicio · Spray · Grano · Detune unison · Vel. LFO 1 · Vel. LFO 2 · Transitorio · Arco/aliento · Respiración · Tono fino · XY: X · XY: Y · Dry/Wet filtro · Env 2 → filtro · Vel. LFO 3 · Densidad granos · Pitch aleat. · Ancho granos · Movimiento · Mezcla gran. · Ruido (C) · Armónicos (F) · Tono/ruido (F) · Estéreo (F) · FX Main nivel · Envío Bus 1 · Envío Bus 2 · Nivel Bus 1 · Nivel Bus 2 · ARP Gate · ARP Swing · ARP Densidad · MASTER Amount · MASTER Character · Vida (A) · Forma grano (E) · Tono (D) · Ruido (D, F) | Destino: lo que se mueve. Spray, Grano y Transitorio no actúan en el motor A. Tono fino mueve la afinación ±100 cents, para derivas sutiles. Al final de la lista: Dry/Wet y Env 2 del filtro, velocidad del LFO 3, las texturas de los motores B a F (granos, Movimiento, Mezcla gran., Ruido, Armónicos, Tono/ruido, Estéreo), los niveles y envíos de FX, Gate, Swing y Densidad de ARP · SEQ, y Amount y Character del MASTER (estos últimos siguen a la nota más reciente). |
| `m10Amt` | Cantidad |  | Cantidad: cuánto mueve y en qué sentido, de -100 % a +100 %. A 0 no hace nada. |
| `m11Src` | Fuente | — · LFO 1 · LFO 2 · LFO 3 · Env 2 · Env Amp · Velocidad · Nota · Mod Wheel · Aftertouch · Macro 1 · Macro 2 · Macro 3 · Macro 4 · Aleatorio · Sidechain · Expresión | Fuente: lo que mueve. LFO 1-3, Env 2, Env Amp, Velocidad, Nota, Mod Wheel, Aftertouch, Macro 1-4, Aleatorio (un valor por nota), Sidechain (otra pista; sus ajustes, en el ⚙ junto a su ficha) o Expresión (el pedal). |
| `m11Dst` | Destino | — · Tono · Volumen · Frecuencia filtro · Resonancia · Drive filtro · Morph filtro · Inicio · Spray · Grano · Detune unison · Vel. LFO 1 · Vel. LFO 2 · Transitorio · Arco/aliento · Respiración · Tono fino · XY: X · XY: Y · Dry/Wet filtro · Env 2 → filtro · Vel. LFO 3 · Densidad granos · Pitch aleat. · Ancho granos · Movimiento · Mezcla gran. · Ruido (C) · Armónicos (F) · Tono/ruido (F) · Estéreo (F) · FX Main nivel · Envío Bus 1 · Envío Bus 2 · Nivel Bus 1 · Nivel Bus 2 · ARP Gate · ARP Swing · ARP Densidad · MASTER Amount · MASTER Character · Vida (A) · Forma grano (E) · Tono (D) · Ruido (D, F) | Destino: lo que se mueve. Spray, Grano y Transitorio no actúan en el motor A. Tono fino mueve la afinación ±100 cents, para derivas sutiles. Al final de la lista: Dry/Wet y Env 2 del filtro, velocidad del LFO 3, las texturas de los motores B a F (granos, Movimiento, Mezcla gran., Ruido, Armónicos, Tono/ruido, Estéreo), los niveles y envíos de FX, Gate, Swing y Densidad de ARP · SEQ, y Amount y Character del MASTER (estos últimos siguen a la nota más reciente). |
| `m11Amt` | Cantidad |  | Cantidad: cuánto mueve y en qué sentido, de -100 % a +100 %. A 0 no hace nada. |
| `m12Src` | Fuente | — · LFO 1 · LFO 2 · LFO 3 · Env 2 · Env Amp · Velocidad · Nota · Mod Wheel · Aftertouch · Macro 1 · Macro 2 · Macro 3 · Macro 4 · Aleatorio · Sidechain · Expresión | Fuente: lo que mueve. LFO 1-3, Env 2, Env Amp, Velocidad, Nota, Mod Wheel, Aftertouch, Macro 1-4, Aleatorio (un valor por nota), Sidechain (otra pista; sus ajustes, en el ⚙ junto a su ficha) o Expresión (el pedal). |
| `m12Dst` | Destino | — · Tono · Volumen · Frecuencia filtro · Resonancia · Drive filtro · Morph filtro · Inicio · Spray · Grano · Detune unison · Vel. LFO 1 · Vel. LFO 2 · Transitorio · Arco/aliento · Respiración · Tono fino · XY: X · XY: Y · Dry/Wet filtro · Env 2 → filtro · Vel. LFO 3 · Densidad granos · Pitch aleat. · Ancho granos · Movimiento · Mezcla gran. · Ruido (C) · Armónicos (F) · Tono/ruido (F) · Estéreo (F) · FX Main nivel · Envío Bus 1 · Envío Bus 2 · Nivel Bus 1 · Nivel Bus 2 · ARP Gate · ARP Swing · ARP Densidad · MASTER Amount · MASTER Character · Vida (A) · Forma grano (E) · Tono (D) · Ruido (D, F) | Destino: lo que se mueve. Spray, Grano y Transitorio no actúan en el motor A. Tono fino mueve la afinación ±100 cents, para derivas sutiles. Al final de la lista: Dry/Wet y Env 2 del filtro, velocidad del LFO 3, las texturas de los motores B a F (granos, Movimiento, Mezcla gran., Ruido, Armónicos, Tono/ruido, Estéreo), los niveles y envíos de FX, Gate, Swing y Densidad de ARP · SEQ, y Amount y Character del MASTER (estos últimos siguen a la nota más reciente). |
| `m12Amt` | Cantidad |  | Cantidad: cuánto mueve y en qué sentido, de -100 % a +100 %. A 0 no hace nada. |
| `m13Src` | Fuente | — · LFO 1 · LFO 2 · LFO 3 · Env 2 · Env Amp · Velocidad · Nota · Mod Wheel · Aftertouch · Macro 1 · Macro 2 · Macro 3 · Macro 4 · Aleatorio · Sidechain · Expresión | Fuente: lo que mueve. LFO 1-3, Env 2, Env Amp, Velocidad, Nota, Mod Wheel, Aftertouch, Macro 1-4, Aleatorio (un valor por nota), Sidechain (otra pista; sus ajustes, en el ⚙ junto a su ficha) o Expresión (el pedal). |
| `m13Dst` | Destino | — · Tono · Volumen · Frecuencia filtro · Resonancia · Drive filtro · Morph filtro · Inicio · Spray · Grano · Detune unison · Vel. LFO 1 · Vel. LFO 2 · Transitorio · Arco/aliento · Respiración · Tono fino · XY: X · XY: Y · Dry/Wet filtro · Env 2 → filtro · Vel. LFO 3 · Densidad granos · Pitch aleat. · Ancho granos · Movimiento · Mezcla gran. · Ruido (C) · Armónicos (F) · Tono/ruido (F) · Estéreo (F) · FX Main nivel · Envío Bus 1 · Envío Bus 2 · Nivel Bus 1 · Nivel Bus 2 · ARP Gate · ARP Swing · ARP Densidad · MASTER Amount · MASTER Character · Vida (A) · Forma grano (E) · Tono (D) · Ruido (D, F) | Destino: lo que se mueve. Spray, Grano y Transitorio no actúan en el motor A. Tono fino mueve la afinación ±100 cents, para derivas sutiles. Al final de la lista: Dry/Wet y Env 2 del filtro, velocidad del LFO 3, las texturas de los motores B a F (granos, Movimiento, Mezcla gran., Ruido, Armónicos, Tono/ruido, Estéreo), los niveles y envíos de FX, Gate, Swing y Densidad de ARP · SEQ, y Amount y Character del MASTER (estos últimos siguen a la nota más reciente). |
| `m13Amt` | Cantidad |  | Cantidad: cuánto mueve y en qué sentido, de -100 % a +100 %. A 0 no hace nada. |
| `m14Src` | Fuente | — · LFO 1 · LFO 2 · LFO 3 · Env 2 · Env Amp · Velocidad · Nota · Mod Wheel · Aftertouch · Macro 1 · Macro 2 · Macro 3 · Macro 4 · Aleatorio · Sidechain · Expresión | Fuente: lo que mueve. LFO 1-3, Env 2, Env Amp, Velocidad, Nota, Mod Wheel, Aftertouch, Macro 1-4, Aleatorio (un valor por nota), Sidechain (otra pista; sus ajustes, en el ⚙ junto a su ficha) o Expresión (el pedal). |
| `m14Dst` | Destino | — · Tono · Volumen · Frecuencia filtro · Resonancia · Drive filtro · Morph filtro · Inicio · Spray · Grano · Detune unison · Vel. LFO 1 · Vel. LFO 2 · Transitorio · Arco/aliento · Respiración · Tono fino · XY: X · XY: Y · Dry/Wet filtro · Env 2 → filtro · Vel. LFO 3 · Densidad granos · Pitch aleat. · Ancho granos · Movimiento · Mezcla gran. · Ruido (C) · Armónicos (F) · Tono/ruido (F) · Estéreo (F) · FX Main nivel · Envío Bus 1 · Envío Bus 2 · Nivel Bus 1 · Nivel Bus 2 · ARP Gate · ARP Swing · ARP Densidad · MASTER Amount · MASTER Character · Vida (A) · Forma grano (E) · Tono (D) · Ruido (D, F) | Destino: lo que se mueve. Spray, Grano y Transitorio no actúan en el motor A. Tono fino mueve la afinación ±100 cents, para derivas sutiles. Al final de la lista: Dry/Wet y Env 2 del filtro, velocidad del LFO 3, las texturas de los motores B a F (granos, Movimiento, Mezcla gran., Ruido, Armónicos, Tono/ruido, Estéreo), los niveles y envíos de FX, Gate, Swing y Densidad de ARP · SEQ, y Amount y Character del MASTER (estos últimos siguen a la nota más reciente). |
| `m14Amt` | Cantidad |  | Cantidad: cuánto mueve y en qué sentido, de -100 % a +100 %. A 0 no hace nada. |
| `m15Src` | Fuente | — · LFO 1 · LFO 2 · LFO 3 · Env 2 · Env Amp · Velocidad · Nota · Mod Wheel · Aftertouch · Macro 1 · Macro 2 · Macro 3 · Macro 4 · Aleatorio · Sidechain · Expresión | Fuente: lo que mueve. LFO 1-3, Env 2, Env Amp, Velocidad, Nota, Mod Wheel, Aftertouch, Macro 1-4, Aleatorio (un valor por nota), Sidechain (otra pista; sus ajustes, en el ⚙ junto a su ficha) o Expresión (el pedal). |
| `m15Dst` | Destino | — · Tono · Volumen · Frecuencia filtro · Resonancia · Drive filtro · Morph filtro · Inicio · Spray · Grano · Detune unison · Vel. LFO 1 · Vel. LFO 2 · Transitorio · Arco/aliento · Respiración · Tono fino · XY: X · XY: Y · Dry/Wet filtro · Env 2 → filtro · Vel. LFO 3 · Densidad granos · Pitch aleat. · Ancho granos · Movimiento · Mezcla gran. · Ruido (C) · Armónicos (F) · Tono/ruido (F) · Estéreo (F) · FX Main nivel · Envío Bus 1 · Envío Bus 2 · Nivel Bus 1 · Nivel Bus 2 · ARP Gate · ARP Swing · ARP Densidad · MASTER Amount · MASTER Character · Vida (A) · Forma grano (E) · Tono (D) · Ruido (D, F) | Destino: lo que se mueve. Spray, Grano y Transitorio no actúan en el motor A. Tono fino mueve la afinación ±100 cents, para derivas sutiles. Al final de la lista: Dry/Wet y Env 2 del filtro, velocidad del LFO 3, las texturas de los motores B a F (granos, Movimiento, Mezcla gran., Ruido, Armónicos, Tono/ruido, Estéreo), los niveles y envíos de FX, Gate, Swing y Densidad de ARP · SEQ, y Amount y Character del MASTER (estos últimos siguen a la nota más reciente). |
| `m15Amt` | Cantidad |  | Cantidad: cuánto mueve y en qué sentido, de -100 % a +100 %. A 0 no hace nada. |
| `m16Src` | Fuente | — · LFO 1 · LFO 2 · LFO 3 · Env 2 · Env Amp · Velocidad · Nota · Mod Wheel · Aftertouch · Macro 1 · Macro 2 · Macro 3 · Macro 4 · Aleatorio · Sidechain · Expresión | Fuente: lo que mueve. LFO 1-3, Env 2, Env Amp, Velocidad, Nota, Mod Wheel, Aftertouch, Macro 1-4, Aleatorio (un valor por nota), Sidechain (otra pista; sus ajustes, en el ⚙ junto a su ficha) o Expresión (el pedal). |
| `m16Dst` | Destino | — · Tono · Volumen · Frecuencia filtro · Resonancia · Drive filtro · Morph filtro · Inicio · Spray · Grano · Detune unison · Vel. LFO 1 · Vel. LFO 2 · Transitorio · Arco/aliento · Respiración · Tono fino · XY: X · XY: Y · Dry/Wet filtro · Env 2 → filtro · Vel. LFO 3 · Densidad granos · Pitch aleat. · Ancho granos · Movimiento · Mezcla gran. · Ruido (C) · Armónicos (F) · Tono/ruido (F) · Estéreo (F) · FX Main nivel · Envío Bus 1 · Envío Bus 2 · Nivel Bus 1 · Nivel Bus 2 · ARP Gate · ARP Swing · ARP Densidad · MASTER Amount · MASTER Character · Vida (A) · Forma grano (E) · Tono (D) · Ruido (D, F) | Destino: lo que se mueve. Spray, Grano y Transitorio no actúan en el motor A. Tono fino mueve la afinación ±100 cents, para derivas sutiles. Al final de la lista: Dry/Wet y Env 2 del filtro, velocidad del LFO 3, las texturas de los motores B a F (granos, Movimiento, Mezcla gran., Ruido, Armónicos, Tono/ruido, Estéreo), los niveles y envíos de FX, Gate, Swing y Densidad de ARP · SEQ, y Amount y Character del MASTER (estos últimos siguen a la nota más reciente). |
| `m16Amt` | Cantidad |  | Cantidad: cuánto mueve y en qué sentido, de -100 % a +100 %. A 0 no hace nada. |
| `sliceShot` | Trozo ONE SHOT |  | Trozo ONE SHOT: encendido, todas las teclas tocan un solo trozo, el elegido con las flechas, como un one shot propio: cada tecla a su altura, en acordes, con el ADSR y los motores A a F de ONE SHOT. Al soltar la tecla empieza el Release; si el trozo se acaba antes, termina con su Fundido.<br>LOOP Slice; el loop no cambia. |
| `sliceShotPick` | Trozo elegido |  | El trozo que tocan todas las teclas con Trozo ONE SHOT, en el orden de las teclas (el de la tira del editor). Las flechas lo cambian de uno en uno y dan la vuelta en los extremos; las notas que ya suenan siguen con el suyo. |
| `sliceShotHold` | Sostener |  | Trozo ONE SHOT. Apagado (Tal cual): cada trozo suena como es, con su propia forma, y termina donde termina, aunque mantengas la tecla; el Release dice cómo acaba si la sueltas antes. Los mandos del ADSR muestran esa forma, y los trozos están listos en milisegundos.<br>Encendido (Sostener): el motor A lo sostiene con su cama mientras pulsas y tu ADSR lo remodela, como en ONE SHOT; cada trozo tarda 1-2 s en prepararse. Se enciende solo al mover Ataque, Decay, Sustain, Curva o Fundido; Detectado vuelve a Tal cual. |
| `sampleAuto` | Auto Gain | Apagado · Sample · Por trozo | Auto Gain: iguala el volumen que se percibe de cualquier sample, sin tocar su audio. A la derecha, la ganancia que aplica.<br>Sample: una sola para todo el sample; un loop conserva su dinámica.<br>Por trozo: en LOOP con Slice y en Trozo ONE SHOT, cada trozo la suya (en un loop de batería sube también los golpes flojos).<br>Sube o baja 18 dB como mucho y nunca lleva el pico por encima de 0 dB. Mientras actúa, Normalizar no hace nada. |
| `bedLife` | Vida |  | Vida: cuánto se mueve la nota mantenida. En el centro, como siempre. A la derecha se mueve como se movía el propio sample (su volumen por zonas y su afinación), cada vez más y sin repetirse; a la izquierda, más quieta. No cambia el volumen de la nota.<br>Motor A. |
| `grainShape` | Forma |  | Forma: la forma de cada grano. En el centro, la de siempre. A la izquierda, granos redondos y una nube más lisa; a la derecha, granos que golpean y se apagan, como una cuerda pulsada. No cambia el volumen de la nube.<br>Motor E. |
| `newEngines` | Motores nuevos |  | Motores nuevos: los motores B, C, D y F como se hacen desde diciembre de 2026 (la nota larga más limpia, los armónicos seguidos por todo el sonido, el tono, el golpe y el ruido por separado). Los proyectos y presets guardados antes se abren con esto apagado y suenan como sonaban: enciéndelo para oírlos con los de ahora. |
| `toneGain` | Tono (D) |  | Tono: el volumen de lo que tiene nota en el sample, separado de sus golpes y de su ruido. A 0 dB, como en el sample; al mínimo, desaparece.<br>Motor D. |
| `airGain` | Ruido (D, F) |  | Ruido: el volumen del aire, el roce y el soplido del sample, separados de la nota. A 0 dB, como en el sample; al mínimo, desaparece.<br>Motores D y F. |
| `hitPitch` | Golpe al transponer | Sigue la nota · Tono original | Golpe al transponer: qué hace el golpe al tocar otra nota. Sigue la nota: más agudo y corto hacia arriba, como en un sampler clásico. Tono original: suena igual en todo el teclado y sólo cambia la nota; se nota sobre todo en púas, teclas y percusión con nota.<br>Motor D. Atenuado si el sample no tiene golpes. |
| `chordSnap` | Ajustar al acorde |  | Ajustar al acorde: las notas que tocas suenan como la nota más cercana del acorde que suena en Ableton Live. Improvisas y siempre encajas con la canción.<br>Necesita SYNC DAW encendido, el dispositivo MASTER LINK con su pista de acordes elegida, y la canción en marcha.<br>Las notas que ya suenan no cambian con el acorde: el nuevo vale para la siguiente que toques. Sin acorde en ese momento, suenan como sin este botón (o ajustadas a la escala, si lo tienes encendido).<br>Con CHD o ARP · SEQ encendidos no actúa. |
| `arpChords` | Acordes de Live |  | Acordes de Live: el arpegiador o el secuenciador toca solo el acorde que suena en Ableton Live, sin mantener teclas. En Seq, la frase sale de la raíz del acorde.<br>Necesita SYNC DAW encendido, el dispositivo MASTER LINK con su pista de acordes elegida, y la canción en marcha.<br>Si tocas teclas, mandan las tuyas; al soltarlas vuelve el acorde de Live. Sin acorde en ese momento, o en pausa, no suena.<br>Mientras toca el acorde de Live, Latch no actúa. |
| `liveTuning` | Afinación de Live |  | Afinación de Live: Reanima se afina con tu proyecto de Ableton Live. Si su La es 432 Hz, todo suena a 432.<br>Necesita SYNC DAW encendido y el dispositivo MASTER LINK en una pista MIDI. Sigue el La de la afinación (entre 392 y 494 Hz), no los intervalos de una escala microtonal.<br>Actúa como Fino, en todas las notas, con cualquier motor y también en LOOP. El valor se guarda en el proyecto. |

## 2. Tooltips de los efectos

### Hyper/Dimension

Hyper añade voces desafinadas y Dimension abre el estéreo: anchura y cuerpo.

| Mando | Tooltip |
|---|---|
| Velocidad | Velocidad del movimiento de las voces. |
| Detune | Cuánto se desafinan las voces. |
| Voces | Número de voces de Hyper. |
| Mix Hyper | Nivel de las voces de Hyper. |
| Tamaño Dim. | Tamaño del espacio de Dimension. |
| Mix Dim. | Nivel de Dimension. No cambia la suma en mono. |

### Distorsión

Satura o rompe el sonido, con 16 modos. Trabaja sobremuestreada para no ensuciar los agudos.

| Mando | Tooltip |
|---|---|
| Modo | Tipo de distorsión: cada modo tiene su carácter. |
| Drive | Cantidad de distorsión. |
| Bias DC | Desplaza la señal antes de distorsionar, para un carácter asimétrico. |
| Filtro | Filtro antes o después de la distorsión, o apagado. |
| Tipo filtro | Tipo del filtro: grave, banda o agudo. |
| Frecuencia | Frecuencia del filtro. |
| Q | Resonancia del filtro. |

### Flanger

Barrido metálico de un retardo muy corto.

| Mando | Tooltip |
|---|---|
| Velocidad | Velocidad del barrido. |
| Profundidad | Amplitud del barrido. |
| Feedback | Realimentación: más metálico y resonante; negativa cambia el color. |
| Fase estéreo | Desfase del barrido entre izquierda y derecha. |

### Phaser

Barrido suave de muescas en el espectro.

| Mando | Tooltip |
|---|---|
| Velocidad | Velocidad del barrido. |
| Profundidad | Amplitud del barrido. |
| Frecuencia | Frecuencia central del barrido. |
| Feedback | Realimentación: más marcado y resonante. |
| Fase estéreo | Desfase del barrido entre izquierda y derecha. |
| Etapas | Número de etapas: más etapas, más muescas. |

### Chorus

Dobla el sonido con pequeñas variaciones de tono: anchura y movimiento.

| Mando | Tooltip |
|---|---|
| Velocidad | Velocidad de la modulación. |
| Delay 1 | Retardo de la primera voz. |
| Delay 2 | Retardo de la segunda voz. |
| Profundidad | Cuánto varía el tono de las voces. |
| Feedback | Realimentación de las voces. |
| Filtro LP | Quita agudos del sonido procesado. |

### Delay

Repeticiones, libres o a tempo del proyecto.

| Mando | Tooltip |
|---|---|
| Sync | Sigue el tempo del proyecto. |
| Tiempo L | Tiempo del canal izquierdo, sin Sync. |
| Tiempo R | Tiempo del canal derecho, sin Sync ni Link. |
| División L | Tiempo del canal izquierdo, con Sync. |
| División R | Tiempo del canal derecho, con Sync y sin Link. |
| Link | Usa el tiempo izquierdo en los dos canales. |
| Feedback | Cuántas repeticiones suenan (realimentación). |
| Modo | Normal: cada canal repite por su lado. Ping-Pong: las repeticiones saltan de lado. Tap→Delay: añade un retardo previo. |
| Filtro | Frecuencia central del filtro de las repeticiones. |
| Ancho filtro | Ancho de ese filtro, en octavas: más ancho, más limpio. |

### Compresor

Iguala el volumen. En multibanda trabaja por separado graves, medios y agudos.

| Mando | Tooltip |
|---|---|
| Threshold | Nivel a partir del cual empieza a comprimir. |
| Ratio | Cuánto reduce lo que pasa del Threshold. |
| Ataque | Lo rápido que empieza a comprimir. |
| Release | Lo rápido que deja de comprimir. |
| Ganancia | Sube el nivel de salida. |
| Multibanda | Comprime por separado graves, medios y agudos. |
| Upward | En multibanda, cuánto sube lo que queda por debajo del Threshold. |

### Reverb

Espacio y cola, con cinco tipos de sala.

| Mando | Tooltip |
|---|---|
| Tipo | Carácter de la sala. |
| Tamaño | Tamaño del espacio. |
| Decay | Lo que tarda en apagarse la cola. |
| Pre-delay | Tiempo antes de que empiece la reverb. |
| Amortig. | Cuánto se apagan los agudos en la cola. |
| Low cut | Quita graves de la reverb. |
| High cut | Quita agudos de la reverb. |
| Ancho | Anchura estéreo de la reverb. |

### EQ

Ecualizador de dos bandas para corregir o dar color.

| Mando | Tooltip |
|---|---|
| Banda 1 | Forma de la banda grave. |
| Freq 1 | Frecuencia de la banda grave. |
| Gain 1 | Ganancia de la banda grave. |
| Q 1 | Anchura de la banda grave. |
| Banda 2 | Forma de la banda aguda. |
| Freq 2 | Frecuencia de la banda aguda. |
| Gain 2 | Ganancia de la banda aguda. |
| Q 2 | Anchura de la banda aguda. |

### Filtro

El filtro de Reanima aplicado a toda la mezcla en vez de a cada voz.

| Mando | Tooltip |
|---|---|
| Tipo | Tipo de filtro. |
| Pendiente | Lo pronunciado del corte. |
| Circuito | Carácter del filtro; Clean es limpio. |
| Frecuencia | Frecuencia de corte. |
| Resonancia | Realce alrededor del corte. |
| Drive | Saturación a la entrada; no actúa en Clean. |
| Morph/DJ | Pasa entre tipos, de grave a agudo o entre vocales. |

### Bode

Desplaza todas las frecuencias los mismos hercios: sonidos metálicos e inarmónicos.

| Mando | Tooltip |
|---|---|
| Desplaz. | Cuántos hercios se desplaza el sonido, hacia arriba o hacia abajo. |
| Spread | Desplaza izquierda y derecha en sentidos opuestos. |
| Feedback | Vuelve a desplazar lo ya desplazado, como una escalera. |

### Utility

Ganancia, pan, anchura estéreo, graves en mono e inversión de polaridad.

| Mando | Tooltip |
|---|---|
| Ganancia | Ganancia. |
| Pan | Posición en el estéreo. |
| Ancho | Anchura estéreo: 0 mono, 1 igual, 2 el doble de ancho. |
| Graves mono | Por debajo de esta frecuencia el sonido queda en mono; a 0 no actúa. |
| Invertir L | Invierte la polaridad del canal izquierdo. |
| Invertir R | Invierte la polaridad del canal derecho. |

### Splitter L/H

Divide en graves y agudos. Los efectos siguientes sólo procesan las bandas marcadas como Procesar.

| Mando | Tooltip |
|---|---|
| Cruce | Frecuencia que separa graves y agudos. |
| Nivel graves | Nivel de los graves. |
| Nivel agudos | Nivel de los agudos. |
| Procesar graves | Los efectos siguientes procesan los graves. |
| Procesar agudos | Los efectos siguientes procesan los agudos. |

### Splitter L/M/H

Divide en graves, medios y agudos. Los efectos siguientes sólo procesan las bandas marcadas como Procesar.

| Mando | Tooltip |
|---|---|
| Cruce 1 | Frecuencia que separa graves y medios. |
| Cruce 2 | Frecuencia que separa medios y agudos. |
| Nivel graves | Nivel de los graves. |
| Nivel medios | Nivel de los medios. |
| Nivel agudos | Nivel de los agudos. |
| Procesar graves | Los efectos siguientes procesan los graves. |
| Procesar medios | Los efectos siguientes procesan los medios. |
| Procesar agudos | Los efectos siguientes procesan los agudos. |

### Splitter M/S

Divide en centro y lados. Los efectos siguientes sólo procesan lo marcado como Procesar.

| Mando | Tooltip |
|---|---|
| Nivel mid | Nivel del centro. |
| Nivel side | Nivel de los lados. |
| Procesar mid | Los efectos siguientes procesan el centro. |
| Procesar side | Los efectos siguientes procesan los lados. |

### Impronta

Colorea el sonido con el espectro de la pista lateral (sidechain): sus graves, medios y agudos moldean el timbre. Sin señal lateral pasa igual. Usa Profundidad en vez de Mix.

| Mando | Tooltip |
|---|---|
| Respuesta | Color: sólo el timbre sigue a la pista lateral. Vocoder: también el volumen. Invertido: suena la pista lateral con el timbre y el volumen de tus notas. |
| Profundidad | Profundidad: cuánto se marca el color de la pista lateral. |
| Sensibilidad | Sube o baja la pista lateral antes de escucharla. |
| Ataque | Lo rápido que el color sigue a la pista cuando sube. |
| Release | Lo rápido que el color vuelve cuando la pista baja. |
| Bandas | Número de bandas: más, más detalle (voces, formantes); menos, un color más amplio. |
| Inclinación | Inclina el color hacia los graves (-) o los agudos (+). |
| Desplazar | Desplaza el color hacia arriba o hacia abajo (formantes más agudos o más graves). |
| Desde | Frecuencia de la banda más grave. |
| Hasta | Frecuencia de la banda más aguda. |

### Phase Distortion

El sonido dobla su propia fase. Auto-PM: la señal mueve su propia fase (más donde es más fuerte): brillo, mordida, armónicos que siguen a la nota. Retardo modulado: un retardo corto cuyo tiempo sigue a los graves filtrados: un roce más oscuro y vivo.

| Mando | Tooltip |
|---|---|
| Modo | Auto-PM: la señal mueve su propia fase. Retardo modulado: un retardo corto que sigue a la señal filtrada. |
| Drive | Cuánto se dobla la fase. |
| Tono | Auto-PM: qué parte del sonido mueve la fase (bajo: sólo los graves la mueven, más suave). |
| Normalizar | Auto-PM: el mismo efecto en los pasajes suaves que en los fuertes. |
| Asimetría | Auto-PM: la mitad positiva mueve más que la negativa (armónicos pares). |
| Corte | Retardo modulado: hasta qué frecuencia la señal mueve el retardo. |
| Resonancia | Retardo modulado: resonancia de ese filtro (un tono propio en el movimiento). |
| Intensidad | Retardo modulado: cuánto puede llegar a moverse el retardo. |
| Estéreo | Cada lado mueve también la fase del otro: más ancho. |

## 3. Otros tooltips de la ventana

| Control | Tooltip |
|---|---|
| ◀ | Preset anterior. |
| Sin preset | Presets. Los de fábrica (250, en 12 categorías por lo que suenan, y por etiquetas de género, carácter, motor y módulo) son plantillas: cambian motor, envolvente, timbre, efectos y, algunos, ARP · SEQ, STEP FX y CHD, y conservan tu sample. Los retirados siguen en «Archivo». Los tuyos se guardan en Documentos/Blackpanda/Reanima/Presets: «— Parámetros» conserva el sample que tengas; «— Parámetros + Sample» trae el suyo. |
| ▶ | Preset siguiente. |
| Guardar | Guarda el sonido actual como preset, con un nombre, en una versión o en las dos: solo con parámetros (para aplicarla a otros samples) y con parámetros + sample (el sonido completo). |
| Musical | Cuánto se atreve el dado. Musical: el dado de siempre, variado pero controlado. Cada nivel tiene sus 1000 tiradas sin repetir. Algunas tiradas de pads, teclas y plucks encienden CHD: entonces Do2–La#2 son sus botones y desde Do3 las teclas blancas tocan los acordes de tu tonalidad. |
| Dado | Dado: un sonido al azar con motores, envolvente, timbre, filtro, macros, matriz, efectos y, en muchas tiradas, ARP · SEQ, STEP FX y CHD; a su izquierda eliges cuánto se atreve (Suave, Musical, Salvaje); se iguala de volumen y se descarta si saldría mudo. No repite ninguna tirada hasta haber salido todas; el preset se llama «Suerte». Respeta tu sample, tu tonalidad, Snap a C y el candado de la envolvente. Deshacer lo recupera. |
| Cargar | Abre un archivo de audio. También puedes arrastrarlo sobre la ventana. |
| explorar | Explorador de samples: tus carpetas de Ableton Live (también las de Splice: lo que Live descarga de su pestaña Splice y la carpeta de la app de Splice) y las que añadas. Clic escucha, doble clic carga. Ableton no deja arrastrar desde su pestaña Splice a un plug-in de otra marca: desde aquí sí llegas a esos samples. |
| Snap a C | Afina el sample al Do más cercano. Si lo activas, se queda activado aunque cambies de preset, uses el dado o vuelvas a abrir el proyecto. |
| (sin nombre) | La tonalidad en uso: la siguen CHD, los grados y el ajuste de notas. Clic: de dónde sale (MANUAL, el sample, el MIDI, el audio externo), la tónica y la escala en MANUAL, y SYNC DAW. |
| (sin nombre) | Cómo rehace Reanima tu sample.<br>A · Reconstrucción: el sample tal cual; si tu envolvente pide más de lo que tiene, lo completa. El más natural.<br>B · Reenvolvente: lo estira con granos para que siga tu envolvente.<br>C · Resíntesis: lo rehace con senos y ruido.<br>D · Híbrido: como B, pero conserva el golpe original.<br>E · Granular: una nube de granos.<br>F · Drone Maker: lo estira hasta mil veces y lo vuelve un drone. |
| engineAdvice | El motor que más se acerca a tu sample. Reanima ha mantenido una nota de este sample con los seis motores, y A es el que más se le parece (o empata).<br>Ya es el que está puesto. |
| Auto | Auto: cada sample nuevo que cargues se pone solo con el motor sugerido (tarda algo más en analizarse). No toca los presets, los proyectos ni el sample que ya tienes. Vale para todos tus proyectos. |
| tab:SONIDO | El sample y cómo suena: motor, timbre, envolvente y voz. Editar convierte la onda en el editor (recorte, bucle, fundidos). |
| (sin nombre) | Rueda: zoom. Doble clic: pone aquí el inicio de la nota. |
| − | Alejar. También con la rueda del ratón sobre la onda. |
| + | Acercar alrededor del inicio. Con la rueda, alrededor del ratón; con Mayús y la rueda, o arrastrando el fondo, te desplazas. |
| Todo | Ver el sample entero. |
| MIDI | Las etiquetas de las notas dicen la tecla que tocas. |
| SONIDO | Las etiquetas dicen la nota que suena: la del sample movida por la tecla, Snap a C, Transponer y Fino (sin bend ni vibrato). Es un cálculo, no una escucha: si la nota detectada del sample está mal, también lo estará. Un sample sin nota clara (percusión, ruido, un acorde) muestra la tecla con «?». |
| GRADO | Las etiquetas dicen el grado de la nota que suena en la tonalidad en uso (GENERADOR): 1 a 7 dentro de la escala; una nota fuera de ella, con # o b. Sin nota clara en el sample, con «?». |
| Filtro dibujado | Enciende el filtro dibujado: dibuja con el ratón cuánto suena cada frecuencia en el panel DRONE MAKER.<br>Motor F. |
| (sin nombre) | Filtro dibujado del motor F: arrastra para dibujar cuánto suena cada frecuencia, de 20 Hz a 20 kHz (de -48 a +12 dB). Doble clic lo deja plano. Dibujar lo enciende. |
| (sin nombre) | Deja sólo los armónicos de la nota del sample (si tiene una nota clara): convierte ruidos y texturas en un drone afinado.<br>Motor F. |
| (sin nombre) | Ancho arm.: anchura de cada armónico que deja Armónicos, en cents. Estrecho suena puro y cristalino; ancho, más natural.<br>Motor F, con Armónicos por encima de 0. |
| (sin nombre) | Tono/ruido: hacia la derecha deja sólo lo tonal; hacia la izquierda, sólo el ruido. En el centro no cambia nada.<br>Motor F. |
| (sin nombre) | Ensancha cada pico del espectro: el drone se vuelve más difuso, como un coro o el viento.<br>Motor F. |
| (sin nombre) | Desplazar: mueve todas las frecuencias los mismos hercios. Rompe la relación entre armónicos: suena metálico e inarmónico.<br>Motor F. |
| (sin nombre) | Seguir: el color del drone cambia como cambiaba el del sample (un piano que se oscurece, una voz que abre y cierra), despacio, para que respire sin perder la calma. Se suma al filtro dibujado. A 0, color fijo.<br>Motor F. |
| (sin nombre) | Añade una copia dos octavas por debajo. El volumen total se mantiene.<br>Motor F. |
| (sin nombre) | Añade una copia una octava por debajo. El volumen total se mantiene.<br>Motor F. |
| (sin nombre) | Añade una copia una quinta por encima. El volumen total se mantiene.<br>Motor F. |
| (sin nombre) | Añade una copia una octava por encima (con +2 oct, el efecto shimmer). El volumen total se mantiene.<br>Motor F. |
| (sin nombre) | Añade una copia dos octavas por encima. El volumen total se mantiene.<br>Motor F. |
| ONE SHOT | ONE SHOT: el sample suena como una nota, con el motor elegido.<br>LOOP: el sample suena como un loop a tempo (Normal) o cortado en trozos, uno por tecla (Slice). Al cargar un sample se elige solo cuando está claro que es un loop. |
| Motores nuevos | Motores nuevos: los motores B, C, D y F como se hacen desde diciembre de 2026 (la nota larga más limpia, los armónicos seguidos por todo el sonido, el tono, el golpe y el ruido por separado). Los proyectos y presets guardados antes se abren con esto apagado y suenan como sonaban: enciéndelo para oírlos con los de ahora. |
| (sin nombre) | Qué pasa al tocar lejos de la nota del sample.<br>Re-Pitch: sampler clásico; más agudo, más rápido y más corto.<br>Tonos: misma duración y mismo timbre. Para notas con tono claro (voces, vientos, cuerdas, bajos, teclas). Si el sample es un acorde o no tiene un tono estable, Reanima usa Textura y el menú dice «Tonos → Textura».<br>Textura: misma duración; el timbre sube y baja con la nota. Para pads, acordes y ruidos.<br>En el motor E sólo actúa mientras la nube avanza (Deriva distinta de 0). |
| (sin nombre) | Natural: la nota cae como en el sample, como un piano con el pedal pisado.<br>Sostenido: la nota se mantiene mientras pulsas la tecla, como un sintetizador (Caída sus. no actúa).<br>Motores A, B, C y D. |
| (sin nombre) | Con qué se mantiene la nota cuando el sample ya no da más.<br>Loop: un bucle sin costuras. Granular: granos del sample que se mueven. Freeze: un instante congelado que respira.<br>Motores B y D, con Sustain Sostenido o Modo ADSR Sintetizador (en Natural no se llega a oír). |
| Trozo OFF | Trozo ONE SHOT: encendido, todas las teclas tocan el trozo elegido como un one shot propio, cada una a su altura (Do3 tal como se grabó), con todo lo de ONE SHOT: motor A–F, ADSR, filtro, matriz y efectos. Puedes tocar acordes. Las flechas eligen el trozo. El loop y sus cortes no se tocan. |
| slice-shot-prev | Trozo anterior (desde el primero, el último). |
| slice-shot-next | Trozo siguiente (desde el último, el primero). |
| Reverse | Toca el sample al revés. Reanima vuelve a analizarlo y pone la envolvente en los valores detectados. |
| Sostener | Trozo ONE SHOT. Apagado (Tal cual): cada trozo suena como es, con su propia forma, y termina donde termina, aunque mantengas la tecla; el Release dice cómo acaba si la sueltas antes. Los mandos del ADSR muestran esa forma, y los trozos están listos en milisegundos.<br>Encendido (Sostener): el motor A lo sostiene con su cama mientras pulsas y tu ADSR lo remodela, como en ONE SHOT; cada trozo tarda 1-2 s en prepararse. Se enciende solo al mover Ataque, Decay, Sustain, Curva o Fundido; Detectado vuelve a Tal cual. |
| Stretch | Estira o encoge el sample para que el ataque y el decay duren lo que marcan Ataque y Decay, sin cambiar la afinación. Apagado, la envolvente sólo cambia el volumen. Sólo se nota si tu envolvente es distinta de la detectada.<br>Motores B, C y D. |
| (sin nombre) | Un vaivén lento de volumen y afinación en la nota mantenida, como el arco o el aliento de un músico.<br>Motores A, B, C y D, con Sustain Sostenido o Modo ADSR Sintetizador. |
| (sin nombre) | Vida: cuánto se mueve la nota mantenida. En el centro, como siempre. A la derecha se mueve como se movía el propio sample (su volumen por zonas y su afinación), cada vez más y sin repetirse; a la izquierda, más quieta. No cambia el volumen de la nota.<br>Motor A. |
| (sin nombre) | Hace cada nota algo distinta en afinación, volumen y brillo, para que las repeticiones no suenen idénticas. No toca el ataque ni la envolvente.<br>Motores A, B, C y D. |
| (sin nombre) | Dónde empieza a sonar la nota dentro del sample. También se arrastra la línea INICIO de la forma de onda. Pásalo del golpe para quitarle el ataque a un sonido. |
| (sin nombre) | Cuánto dura el golpe original que se conserva al principio de la nota, antes de los senos.<br>Motor C. |
| (sin nombre) | Golpe: el volumen de lo que golpea en el sample (el macillo, la púa, el ataque). Súbelo para más pegada, bájalo para una entrada más suave. En el motor D son todos los golpes del sample, y al mínimo desaparecen; en el C, el principio de la nota.<br>Motores C y D. |
| (sin nombre) | Textura: mezcla una nube de granos del propio sample con la nota, sin cambiar de motor. Sigue a la nota y a tu envolvente.<br>Motores A, B, C y D. |
| (sin nombre) | Tono: el volumen de lo que tiene nota en el sample, separado de sus golpes y de su ruido. A 0 dB, como en el sample; al mínimo, desaparece.<br>Motor D. |
| (sin nombre) | Ruido: el volumen del aire, el roce y el soplido del sample, separados de la nota. A 0 dB, como en el sample; al mínimo, desaparece.<br>Motores D y F. |
| (sin nombre) | Golpe al transponer: qué hace el golpe al tocar otra nota. Sigue la nota: más agudo y corto hacia arriba, como en un sampler clásico. Tono original: suena igual en todo el teclado y sólo cambia la nota; se nota sobre todo en púas, teclas y percusión con nota.<br>Motor D. Atenuado si el sample no tiene golpes. |
| (sin nombre) | Duración de cada grano. Corto suena más granulado; largo, más suave.<br>Motores B, D y E (en B y D se nota sobre todo con Sustain Sostenido). |
| (sin nombre) | Cuánto se dispersan los granos alrededor de su posición. Más Spray, sonido más difuso.<br>Motor E; en B y D, con Modo sustain Granular. |
| (sin nombre) | A qué velocidad y en qué sentido avanzan los granos mientras suena la nota: a 0 se quedan quietos (congelado), a +100 % avanzan como el sample, en negativo retroceden.<br>Motor E; en B y D, con Modo sustain Granular. |
| (sin nombre) | Quita los altibajos de volumen del sample antes de aplicar tu envolvente: a 0 % respeta su forma, a 100 % queda plano. Súbelo si el sample tiene trémolo o golpes que no quieres repetir.<br>Motores B, C y D. |
| (sin nombre) | Cuánto tarda la nota en pasar del sample a su parte sostenida (Loop, Granular o Freeze), con un fundido de potencia constante.<br>Motores B y D. |
| (sin nombre) | Cuánta parte sostenida hay al final de ese fundido. Por debajo del 100 % sigue sonando también el sample.<br>Motores B y D. |
| (sin nombre) | La nota mantenida cambia de color como lo hacía el sample en ese momento (un piano que se oscurece, una cuerda que se abre) en vez de quedarse en un color fijo. Sólo cambia el timbre, nunca el volumen. A 0, color fijo.<br>Motores B y D, con Sustain Sostenido. |
| (sin nombre) | Cuántos senos rehacen el sonido. Menos suena más simple y gasta menos CPU.<br>Motor C. |
| (sin nombre) | Volumen de la parte de ruido del sonido: aire, roce, soplido.<br>Motor C. |
| (sin nombre) | De qué punto del sample salen los granos (motor E) o desde dónde lee el drone (motor F), sin contar los silencios del principio y del final. La zona GRANULAR o DRONE de la forma de onda lo muestra.<br>Motores E y F. |
| (sin nombre) | Forma: la forma de cada grano. En el centro, la de siempre. A la izquierda, granos redondos y una nube más lisa; a la derecha, granos que golpean y se apagan, como una cuerda pulsada. No cambia el volumen de la nube.<br>Motor E. |
| (sin nombre) | Granos que nacen por segundo. Pocos suenan a partículas sueltas; muchos, a una nube continua.<br>Motor E. |
| (sin nombre) | Ritmo: los granos nacen a tempo del DAW (1/4, 1/8, tresillos...) en lugar de según la Densidad. Libre: según la Densidad, con algo de azar.<br>Motor E. |
| (sin nombre) | Pitch aleat.: cada grano se desafina al azar hasta estos semitonos, arriba o abajo. Da brillo y movimiento.<br>Motor E. |
| (sin nombre) | Al revés: qué parte de los granos suena al revés.<br>Motor E. |
| (sin nombre) | Ancho granos: cuánto se reparten los granos por el estéreo.<br>Motor E. |
| Coherente | Coloca los granos a un número entero de periodos de la nota, para que se sumen en fase: la nota suena entera y limpia (un bajo deja de sonar a ruido) a cambio de menos nube. Necesita un sample con nota; no afecta a los granos con Pitch aleat. o Al revés. Al cargar un sample con una nota clara se enciende solo.<br>Motor E. |
| (sin nombre) | Cuántas veces más despacio se lee el sample: a x1 avanza a su velocidad; a x1000, un segundo dura más de un cuarto de hora. No actúa con Congelar.<br>Motor F. |
| (sin nombre) | Estéreo: a 0, los dos canales comparten fase y el drone suena igual en mono; a 100 %, son independientes y muy anchos.<br>Motor F. |
| (sin nombre) | Tamaño de cada trozo que analiza el drone. Pequeño conserva movimiento y suena más áspero; grande, más liso y difuminado. A 96 kHz o más, el mayor se limita a 0,7 s.<br>Motor F. |
| Congelar | Detiene la lectura: el drone se queda en un solo instante del sonido.<br>Motor F. |
| (sin nombre) | Normal: el loop entero en bucle, ajustado al tempo; las teclas sólo cambian su tono (Do3 = tono original).<br>Slice: el loop cortado en trozos; cada tecla desde Primera nota toca uno, a su velocidad original. |
| (sin nombre) | Duración musical del loop. Auto usa la detectada (por el nombre, la duración o el ritmo). Corrígela si el loop va al doble o a la mitad de tempo. |
| (sin nombre) | Calidad: cómo se estira el loop con Warp (en su tono y tempo originales suena igual con todas).<br>Auto: Beats si es rítmico, Complex si no.<br>Beats: cada golpe intacto en su sitio. Baterías.<br>Complex: melodías, acordes y mezclas, con poca CPU.<br>Complex Pro: conserva los formantes al transponer (voces); en bajos, mejor Complex.<br>Rubber Band: más pegada en golpes y guitarras; tarda un segundo o dos en prepararse y mientras suena Complex. |
| (sin nombre) | Ventana: toca sólo una parte del loop, de 1/32 a 4 compases, en bucle y a tempo. Completo: el loop entero. Arrastra la ventana sobre la forma de onda para moverla; en el editor (Editar, en SONIDO), sus bordes son INICIO y FINAL.<br>LOOP Normal. |
| (sin nombre) | Cortes: dónde se corta el loop en Slice.<br>Transitorios: en cada golpe detectado (Sensibilidad decide cuántos).<br>Rejilla: en partes iguales (División).<br>MANUAL: tus marcadores (doble clic en la onda añade o quita; arrastra para mover). |
| (sin nombre) | Tamaño de cada trozo con Cortes en Rejilla: 1/16 da cuatro trozos por tiempo. Cada corte se adelanta al golpe más cercano para no partir un ataque. |
| Warp | Warp: el tempo marca la duración y la tecla marca el tono, cada uno por su lado. Apagado, como un sampler clásico: más agudo, más rápido. |
| Tempo DAW | Tempo DAW: el loop se estira o se encoge para seguir el tempo del proyecto. Apagado, conserva su tempo original.<br>Con Warp encendido. |
| Play | Play: el loop suena con el Play del DAW, alineado al compás, y se para con él; las teclas sólo cambian su tono. Sin Warp o sin «Tempo del host», va a su propia velocidad. Apagado, suena mientras mantienes una tecla.<br>LOOP Normal. |
| Thru | Thru: cada tecla toca desde su trozo hasta el final del sample, en vez de parar en el corte siguiente.<br>LOOP Slice. |
| Por golpe | Por golpe: la ENVOLVENTE, ENV 2 y TIMBRE vuelven a empezar en cada golpe del loop (Normal) o en cada trozo (Slice), así dan forma a cada golpe en vez de al loop entero. Los golpes son los cortes que marca Sensibilidad. |
| (sin nombre) | BPM original del loop. En 0 (Auto) usa el detectado. Escríbelo si el loop no sigue bien el tempo del proyecto. |
| (sin nombre) | Más alto corta también en los golpes suaves (más trozos); más bajo, sólo en los fuertes.<br>Con Cortes en Transitorios. |
| (sin nombre) | Dónde empieza la Ventana, en tiempos desde el principio del loop. Al arrastrarla se pega a semicorcheas (Alt: libre).<br>LOOP Normal, con una Ventana elegida. |
| (sin nombre) | La tecla del primer trozo (Do3 de serie); los siguientes van en las teclas de arriba.<br>LOOP Slice. |
| (sin nombre) | Fundido antes del final de cada trozo, para que un corte en mitad de un sonido no haga clic. 2 ms no se oye; súbelo si oyes un clic al final de los trozos largos.<br>LOOP Slice. |
| (sin nombre) | Qué gesto real acompaña a la nota. » marca el que mejor encaja con este sample.<br>Piano: tecla, macillo, apagador y pedal (sintes y plucks). Piano real: pianos, Rhodes, Wurlitzer y clavinet.<br>Púa / Púa guitarra / Pulsado real: púa o dedo sobre cuerda.<br>Arco / Arco real: mordida, roce y salida del arco.<br>Tecla: órgano o clave. Soplo / Soplo real: lengua y aire.<br>Del sample: el propio ataque del sample, a la altura de la nota. |
| (sin nombre) | Brillo (fuerza → brillo): cuanto más suave tocas, más oscura suena la nota, como en un instrumento real. A 0, todas igual de brillantes. |
| (sin nombre) | Gesto (arco o aliento): cuanto más lento es el Ataque, más oscura empieza la nota y se abre al llegar arriba, como un arco o un soplo. En el motor A actúa cuando alargas el Ataque bastante más que el del sample. |
| (sin nombre) | Apagado: los agudos se apagan antes que los graves, como en una cuerda o un piano, al soltar la tecla y mientras la nota cae. |
| (sin nombre) | Resolución del sonido. A 24 no cambia nada; cuanto más baja, más sucio y digital. Prueba 12 para un sampler de los 80. |
| (sin nombre) | Muestreo: baja la frecuencia de muestreo para un color lo-fi (1x no cambia nada). Suena igual a cualquier frecuencia del proyecto. |
| (sin nombre) | Mecanismo: volumen del gesto de un instrumento real que acompaña a la nota (elige el tipo en el menú del título TIMBRE): un golpe al pulsar, otro al soltar y, con Arco y Soplo, su roce o aire mientras suena. A 0, apagado. |
| (sin nombre) | Entrada: volumen del golpe al pulsar la tecla (macillo, púa, mordida del arco, lengua, pedal al pisarlo), sobre Mecanismo. A -60 dB no suena. |
| (sin nombre) | Salida: volumen del golpe al soltar la tecla (apagador, dedos parando la cuerda, arco al dejarla, pedal al soltarlo), sobre Mecanismo. A -60 dB no suena. |
| (sin nombre) | Adaptar: cuánto se funde el gesto con el sample (cae en su primer pico, toma su color y resuena en la nota). A 0, la grabación del gesto tal cual. No actúa con Del sample. |
| Oír todo | Para juzgar Mecanismo de oído: todo, solo la nota (sin Mecanismo) o solo el golpe (la nota en silencio). No se guarda en el proyecto. |
| Por golpe | Por golpe: Mecanismo da su golpe de tecla en cada golpe del loop, más fuerte en los fuertes. Apagado, sólo al pulsar y soltar la tecla.<br>En LOOP con Por golpe. |
| (sin nombre) | Recomendado: Arco (99 %)<br><br>Cuánto encaja cada gesto de Mecanismo con este sample y con el ataque que le das: mira el ataque, si el sonido se sostiene, si tiene golpe propio, tono o ruido, y su registro. Es una guía: cualquier gesto se puede elegir. |
| On | Enciende o apaga Mecanismo sin tocar sus ajustes, para comparar el sample con y sin su gesto. |
| Fijar ADSR | Candado cerrado: al cargar otro sample, la envolvente se queda como está. Abierto: toma los valores detectados en el sample nuevo. |
| (sin nombre) | Remodelar: tu ADSR cambia la forma del sample y conserva su carácter; con los valores detectados suena como el original.<br>Sintetizador: el sample se vuelve un tono continuo y plano y tu ADSR lo modela desde cero, como en un sintetizador clásico.<br>Cambiar de modo no mueve ningún mando. Motores A, B, C y D, en ONE SHOT. |
| Detectado | Vuelve a poner los mandos ADSR en los valores detectados en el sample. Con ellos y en modo Remodelar, el motor A toca el archivo tal cual. |
| (sin nombre) | Ataque: tiempo hasta el máximo volumen. Empieza en el valor detectado en el sample; más largo, entrada progresiva. |
| (sin nombre) | Decay: tiempo que tarda en caer del máximo al nivel de Sustain. |
| (sin nombre) | Sustain: el nivel que se mantiene mientras sigue pulsada la tecla. En el motor A, si es mayor que el del sample, Reanima completa lo que falta. |
| (sin nombre) | Release: tiempo que tarda la nota en apagarse al soltar la tecla. En el motor A, con la envolvente cambiada, nunca baja de 60 ms para que el final no golpee. |
| (sin nombre) | Curva: la forma del Ataque. Por debajo de 1 sube rápido al principio; por encima, arranca lento y acelera. |
| (sin nombre) | Caída sus.: cuántos dB por segundo cae el Sustain, como una nota de piano que se apaga. A 0 no cae.<br>Con Sustain Natural. |
| (sin nombre) | Golpe: si pones un Ataque más rápido que el del sample, crea la pegada que le falta con los agudos del propio sonido.<br>Motor A, con un Ataque más corto que el detectado. |
| (sin nombre) | Vel → Amp: cuánto cambia el volumen con la fuerza de la nota. A 0, todas suenan igual de fuertes. |
| (sin nombre) | Vel → Atq (velocidad al ataque): cuanto más suave tocas, más tarda la nota en subir (hasta cuatro veces el Ataque). Para cuerdas y vientos que entran despacio. A 0 no cambia nada. |
| (sin nombre) | Poly: varias notas a la vez (hasta 32).<br>Mono: una sola nota.<br>Legato: una sola nota, que no vuelve a atacar si la anterior sigue pulsada. |
| (sin nombre) | Tiempo que tarda el tono en deslizarse de una nota a la siguiente. Para bajos y leads, con Mono o Legato. |
| (sin nombre) | Sube o baja la afinación en semitonos (±48). |
| (sin nombre) | Afinación fina, en centésimas de semitono (±100). |
| (sin nombre) | Voces: copias de cada nota sonando a la vez (de 1 a 16), para dar cuerpo y anchura. Cada voz gasta CPU.<br>En ONE SHOT. |
| (sin nombre) | Detune: cuánto se separan en afinación las Voces. Fino al principio, amplio al final (al 100 %, ±50 cents las exteriores).<br>Con Voces por encima de 1. |
| (sin nombre) | Blend: volumen de las Voces exteriores respecto a la central.<br>Con Voces por encima de 1. |
| (sin nombre) | Ancho: separación estéreo de las Voces.<br>Con Voces por encima de 1. |
| (sin nombre) | Rueda: zoom. Arrastra las líneas para el inicio, el fin, los fundidos y el bucle. |
| Recortar | Deja sólo la parte seleccionada. |
| Borrar | Quita la parte seleccionada (Supr). |
| Silencio | Deja la parte seleccionada en silencio, sin cambiar la duración. |
| Copiar | Copia la selección (Ctrl+C). |
| Cortar | Copia la selección y la quita (Ctrl+X). |
| Pegar | Pega lo copiado en el punto marcado con un clic, o en lugar de la selección (Ctrl+V). Puede venir de otro sample. |
| Invertir | Da la vuelta a la parte seleccionada. |
| Fundido ↗ | La parte seleccionada sube desde el silencio. |
| Fundido ↘ | La parte seleccionada baja hasta el silencio. |
| Normalizar | Sube o baja la selección hasta que su pico llegue a -0,1 dB. |
| Ganancia ▾ | Sube o baja el volumen de la selección. |
| Bucle sin costura | Escribe en el audio el fundido cruzado del bucle (con la duración de Cruce), para que el salto no se oiga en ningún sampler. Después Cruce pasa a 0. |
| Cruces por cero | Ajusta los bordes de la selección y el punto de pegado al cruce por cero más cercano, para que los cortes no hagan clic. |
| Imán | Ajuste a la rejilla (tecla G): los bordes de la selección y las líneas van a la rejilla al arrastrarlos, con precisión de una muestra. Con tempo, la rejilla son los tiempos del loop (o el tempo del proyecto); sin tempo, segundos y milisegundos. Con Alt, libres. Con el imán no se mueven al cruce por cero. |
| Auto ▾ | Rejilla del imán. La resolución de la rejilla: Auto (según el zoom) o fija, de 4 compases a 1/64 y tresillos. |
| (sin nombre) | Orden de los trozos (LOOP en Slice): cada casilla es una tecla, desde Primera nota, con el número del trozo que toca. Arrastra una casilla a otro sitio para cambiar el orden; doble clic: el orden del archivo. Las teclas y EXPORTAR (el audio y el MIDI de los trozos) siguen este orden. |
| EXPORTAR ▾ | Lo que suena en el plugin, con todo su proceso (motor, envolventes, filtros, efectos, STEP FX, modulación y salida): en One shot, la nota con su cola; en Loop, el loop entero; en Slice, los trozos en el orden de la tira. Clic: el menú (Remuestrear, guardar el audio, el MIDI de los trozos). Arrastra el botón a una pista de audio de Live para llevarte el sonido; con Mayúsculas y LOOP en Slice, a una pista MIDI para el clip de los trozos. |
| Normalizar | Normalizar: sube o baja el sample para que su pico llegue a 0 dB.<br>Con Auto Gain apagado. |
| Off | Auto Gain: iguala el volumen que se percibe de cualquier sample, sin tocar su audio. A la derecha, la ganancia que aplica.<br>Sample: una sola para todo el sample; un loop conserva su dinámica.<br>Por trozo: en LOOP con Slice y en Trozo ONE SHOT, cada trozo la suya (en un loop de batería sube también los golpes flojos).<br>Sube o baja 18 dB como mucho y nunca lleva el pico por encima de 0 dB. Mientras actúa, Normalizar no hace nada. |
| Sample | Auto Gain: iguala el volumen que se percibe de cualquier sample, sin tocar su audio. A la derecha, la ganancia que aplica.<br>Sample: una sola para todo el sample; un loop conserva su dinámica.<br>Por trozo: en LOOP con Slice y en Trozo ONE SHOT, cada trozo la suya (en un loop de batería sube también los golpes flojos).<br>Sube o baja 18 dB como mucho y nunca lleva el pico por encima de 0 dB. Mientras actúa, Normalizar no hace nada. |
| Por trozo | Auto Gain: iguala el volumen que se percibe de cualquier sample, sin tocar su audio. A la derecha, la ganancia que aplica.<br>Sample: una sola para todo el sample; un loop conserva su dinámica.<br>Por trozo: en LOOP con Slice y en Trozo ONE SHOT, cada trozo la suya (en un loop de batería sube también los golpes flojos).<br>Sube o baja 18 dB como mucho y nunca lleva el pico por encima de 0 dB. Mientras actúa, Normalizar no hace nada. |
| (sin nombre) | Final: dónde termina el sample (la línea FINAL del editor). En el motor A, si tu envolvente pide más, Reanima sigue el sonido desde ahí; en B y D con Sostenido, su fuente de sostenido toma el relevo antes del Final.<br>Motores A, B, C y D (en LOOP, FINAL es el final de la Ventana). |
| (sin nombre) | Fundido entrada: fundido al empezar la nota, desde el Inicio. Quita el clic de empezar en mitad de un sonido.<br>Motores A, B, C y D. |
| (sin nombre) | Fundido salida: fundido antes del Final, para que el sample se apague suave en vez de cortarse.<br>Motores A, B, C y D. |
| (sin nombre) | Ganancia: volumen del sample antes de todo lo demás. |
| On | Repite la zona entre Inicio bucle y Fin bucle mientras suena la nota, como un sampler clásico. En B y D sustituye a la fuente de sostenido; en C, al punto de sostenido.<br>Motores A, B, C y D (en LOOP manda la Ventana). |
| (sin nombre) | Inicio bucle: dónde empieza la zona que se repite, dentro de INICIO y FINAL. También se arrastra la línea verde de la forma de onda.<br>Motores A, B, C y D, con Bucle On. |
| (sin nombre) | Fin bucle: dónde termina la zona que se repite, dentro de INICIO y FINAL. También se arrastra la línea verde de la forma de onda.<br>Motores A, B, C y D, con Bucle On. |
| (sin nombre) | Cruce: fundido entre el final y el principio del bucle, para que el salto no se oiga. De 30 a 60 ms suele bastar. En LOOP, el cruce de la Ventana al volver de FINAL a INICIO (el asa verde antes de FINAL en el editor).<br>Motor A con Bucle On (en B, C y D lo funden sus granos), y LOOP Normal con Ventana. |
| (sin nombre) | Tono de la nota en el tiempo: arranca desplazado y vuelve a su sitio. El punto es el de la última nota que suena. |
| (sin nombre) | Pitch env.: cuántos semitonos se desplaza el tono al empezar la nota antes de volver a su sitio. Positivo cae como un 808 o un tom; negativo, sube. |
| (sin nombre) | Tiempo pitch: lo que tarda el tono en volver a su sitio.<br>Con Pitch env. distinto de 0. |
| Editar | Editar: la onda se convierte en el editor del sample (recortar, borrar, copiar, invertir, fundidos, normalizar, bucle sin costura, EXPORTAR) y debajo salen RECORTE Y NIVEL, BUCLE y ENVOLVENTE DE PITCH. La ENVOLVENTE se queda a la vista. Otro clic vuelve a la onda. |
| tab:MOVIMIENTO | El filtro y lo que mueve el sonido: ENV 2, los LFO, las macros, la expresión MIDI, el sidechain y la matriz. |
| MOVIMIENTO | Enciende o apaga MOVIMIENTO (el interruptor de su pestaña): apagado, el filtro no actúa y ENV 2, los LFO y las macros no modulan nada; la MATRIZ tiene su propio interruptor. Sale y entra con un fundido corto, sin clics. |
| MATRIZ | Enciende o apaga la MATRIZ entera: apagada, ninguna fila modula nada. Sale y entra con un fundido corto, sin clics. |
| (sin nombre) | Arrastra «LFO 1» sobre un mando para modularlo con él (los que puede mover se marcan en verde). La conexión aparece en la MATRIZ al 25 %; clic derecho en el mando o en la fila para ajustarla o quitarla. |
| (sin nombre) | Arrastra «LFO 2» sobre un mando para modularlo con él (los que puede mover se marcan en verde). La conexión aparece en la MATRIZ al 25 %; clic derecho en el mando o en la fila para ajustarla o quitarla. |
| (sin nombre) | Arrastra «LFO 3» sobre un mando para modularlo con él (los que puede mover se marcan en verde). La conexión aparece en la MATRIZ al 25 %; clic derecho en el mando o en la fila para ajustarla o quitarla. |
| (sin nombre) | Arrastra «Env 2» sobre un mando para modularlo con él (los que puede mover se marcan en verde). La conexión aparece en la MATRIZ al 25 %; clic derecho en el mando o en la fila para ajustarla o quitarla. |
| (sin nombre) | Arrastra «Env Amp» sobre un mando para modularlo con él (los que puede mover se marcan en verde). La conexión aparece en la MATRIZ al 25 %; clic derecho en el mando o en la fila para ajustarla o quitarla. |
| (sin nombre) | Arrastra «Velocidad» sobre un mando para modularlo con él (los que puede mover se marcan en verde). La conexión aparece en la MATRIZ al 25 %; clic derecho en el mando o en la fila para ajustarla o quitarla. |
| (sin nombre) | Arrastra «Nota» sobre un mando para modularlo con él (los que puede mover se marcan en verde). La conexión aparece en la MATRIZ al 25 %; clic derecho en el mando o en la fila para ajustarla o quitarla. |
| (sin nombre) | Arrastra «Mod Wheel» sobre un mando para modularlo con él (los que puede mover se marcan en verde). La conexión aparece en la MATRIZ al 25 %; clic derecho en el mando o en la fila para ajustarla o quitarla. |
| (sin nombre) | Arrastra «Aftertouch» sobre un mando para modularlo con él (los que puede mover se marcan en verde). La conexión aparece en la MATRIZ al 25 %; clic derecho en el mando o en la fila para ajustarla o quitarla. |
| (sin nombre) | Arrastra «Macro 1» sobre un mando para modularlo con él (los que puede mover se marcan en verde). La conexión aparece en la MATRIZ al 25 %; clic derecho en el mando o en la fila para ajustarla o quitarla. |
| (sin nombre) | Arrastra «Macro 2» sobre un mando para modularlo con él (los que puede mover se marcan en verde). La conexión aparece en la MATRIZ al 25 %; clic derecho en el mando o en la fila para ajustarla o quitarla. |
| (sin nombre) | Arrastra «Macro 3» sobre un mando para modularlo con él (los que puede mover se marcan en verde). La conexión aparece en la MATRIZ al 25 %; clic derecho en el mando o en la fila para ajustarla o quitarla. |
| (sin nombre) | Arrastra «Macro 4» sobre un mando para modularlo con él (los que puede mover se marcan en verde). La conexión aparece en la MATRIZ al 25 %; clic derecho en el mando o en la fila para ajustarla o quitarla. |
| (sin nombre) | Arrastra «Aleatorio» sobre un mando para modularlo con él (los que puede mover se marcan en verde). La conexión aparece en la MATRIZ al 25 %; clic derecho en el mando o en la fila para ajustarla o quitarla. |
| (sin nombre) | Arrastra «Expresión» sobre un mando para modularlo con él (los que puede mover se marcan en verde). La conexión aparece en la MATRIZ al 25 %; clic derecho en el mando o en la fila para ajustarla o quitarla. |
| (sin nombre) | Arrastra «Sidechain» sobre un mando para modularlo con él (los que puede mover se marcan en verde). La conexión aparece en la MATRIZ al 25 %; clic derecho en el mando o en la fila para ajustarla o quitarla. |
| Sidechain | SIDECHAIN: cómo se oye la entrada lateral (Respuesta, Sensibilidad, Ataque, Release) y lo que da ahora. Elige la fuente «Sidechain» en una fila para que mueva algo. |
| (sin nombre) | Fuente: lo que mueve. LFO 1-3, Env 2, Env Amp, Velocidad, Nota, Mod Wheel, Aftertouch, Macro 1-4, Aleatorio (un valor por nota), Sidechain (otra pista; sus ajustes, en el ⚙ junto a su ficha) o Expresión (el pedal). |
| (sin nombre) | Destino: lo que se mueve. Spray, Grano y Transitorio no actúan en el motor A. Tono fino mueve la afinación ±100 cents, para derivas sutiles. Al final de la lista: Dry/Wet y Env 2 del filtro, velocidad del LFO 3, las texturas de los motores B a F (granos, Movimiento, Mezcla gran., Ruido, Armónicos, Tono/ruido, Estéreo), los niveles y envíos de FX, Gate, Swing y Densidad de ARP · SEQ, y Amount y Character del MASTER (estos últimos siguen a la nota más reciente). |
| (sin nombre) | Cantidad: cuánto mueve y en qué sentido, de -100 % a +100 %. A 0 no hace nada. |
| On | Enciende el filtro de cada voz. Apagado no gasta CPU. |
| (sin nombre) | Tipo de filtro.<br>Lowpass deja pasar los graves; Highpass, los agudos; Bandpass y Notch, una banda sí o no.<br>Morph pasa por todos; DJ va de grave a agudo; Comb y Vowel dan resonancias y vocales.<br>Armónico: realza o atenúa los armónicos de la nota tocada sin perder afinación ni cuerpo; también afina ruidos. |
| (sin nombre) | Pendiente: lo pronunciado del corte. 12 dB suave, 24 dB marcado. |
| (sin nombre) | Circuito: el carácter del filtro. Clean es limpio; OSR, MS2, SMP y PRD añaden saturación y color analógico. |
| (sin nombre) | Respuesta real del filtro con los ajustes actuales, sin modulación, de 20 Hz a 20 kHz. Armónico se dibuja sobre una nota La1 (110 Hz). |
| (sin nombre) | Frecuencia de corte. Con Armónico, el centro de la zona que se trabaja. |
| (sin nombre) | Resonancia: realce alrededor de la frecuencia de corte. Muy alta llega a silbar. |
| (sin nombre) | Drive: saturación a la entrada del filtro.<br>Con un Circuito distinto de Clean. |
| (sin nombre) | Morph/DJ: en Morph pasa entre tipos de filtro; en DJ, de grave a agudo; en Vowel, entre vocales; en Comb cambia el signo de la resonancia.<br>Con Armónico se llama Pares/impares: 0 % sólo los impares (hueco, de clarinete), 50 % todos, 100 % sólo los pares. |
| (sin nombre) | Realce: cuánto suben (+) o bajan (-) los armónicos de la nota dentro de la Región. La fundamental nunca baja y el volumen se mantiene.<br>Filtro Armónico. |
| (sin nombre) | Región: anchura de la zona que se trabaja, en octavas alrededor de Frecuencia. Estrecha toca un grupo de armónicos (un formante); ancha, todos.<br>Filtro Armónico. |
| (sin nombre) | Dry/Wet: mezcla del sonido sin filtrar y filtrado. Por debajo del 100 % filtra en paralelo y conserva cuerpo. |
| (sin nombre) | Keytrack: el corte sigue a la nota tocada. A 100 %, sube una octava por cada octava. Evita que las notas agudas suenen apagadas. |
| (sin nombre) | Env 2 →: cuánto mueve ENV 2 el corte en cada nota, hacia arriba (+) o hacia abajo (-). |
| (sin nombre) | Follower: el propio volumen del sonido mueve el corte; los golpes lo abren (+) o lo cierran (-). |
| (sin nombre) | Fol. ataque: lo rápido que reacciona el Follower cuando el sonido sube.<br>Con Follower distinto de 0. |
| (sin nombre) | Fol. release: lo rápido que vuelve el Follower cuando el sonido baja.<br>Con Follower distinto de 0. |
| (sin nombre) | Forma de la envolvente 2, tal como la hacen las voces. La escala de tiempo es comprimida para que se vean a la vez tiempos cortos y largos. Cada nota que suena (hasta ocho) es un punto con su nombre, sobre la curva: su etapa y su nivel de verdad. La etapa de la más reciente se ilumina; si sueltas antes de tiempo, su release sale discontinuo desde donde estaba. |
| (sin nombre) | Ataque de ENV 2, la envolvente que mueve el filtro (Env 2 →) o lo que conectes en la MATRIZ. |
| (sin nombre) | Decay de ENV 2. |
| (sin nombre) | Sustain de ENV 2. |
| (sin nombre) | Release de ENV 2. |
| (sin nombre) | Forma de onda del LFO: dos ciclos, tal como la hacen las voces. El punto es el LFO de verdad: su fase y su valor en la última nota que suena, con una estela que muestra su velocidad. Sin notas, atenuado: la fase libre a la que se une una nota sin Retrig. Deriva, S&H y una Suavidad por encima de 0 dibujan los valores que de verdad toma. |
| (sin nombre) | Forma de la onda. S&H: un valor al azar en cada ciclo. Deriva: un movimiento lento y aleatorio, distinto en cada nota, como un instrumento real o un analógico (con poca cantidad hacia Tono fino, da vida sin notarse). |
| (sin nombre) | División: la duración de un ciclo del LFO con Sync encendido. |
| (sin nombre) | Velocidad del LFO, en hercios. Con Sync, la marca División. |
| (sin nombre) | Suavidad: redondea esquinas y saltos de la forma; en Deriva, quita el temblor rápido y deja la deriva lenta. A 0 %, la forma tal cual. |
| Sync | Sync: el LFO sigue el tempo del proyecto y su velocidad la marca División. |
| Retrig | Retrig: encendido, cada nota reinicia el LFO; apagado, todas siguen el mismo LFO, que no se detiene. |
| (sin nombre) | Mando libre: conéctalo en la MATRIZ (o arrastra su número sobre un mando) para mover uno o varios destinos a la vez. Se automatiza desde el DAW. |
| (sin nombre) | Aftertouch: cuánto responde el sonido a la presión de la tecla (también al aftertouch polifónico y al soplo, CC2): apretar abre el brillo, sube el volumen y añade vibrato. |
| (sin nombre) | Bend: semitonos que mueve la rueda de pitch en su extremo. |
| (sin nombre) | Vibrato: profundidad del vibrato de la rueda de modulación (y del aftertouch). Al máximo, ±50 cents. |
| (sin nombre) | Vel. vibrato: velocidad de ese vibrato. |
| (sin nombre) | El controlador con el que llega la expresión: CC11 (lo habitual), CC4 o CC7 para un pedal, CC1 para la rueda de modulación o CC2 para un controlador de soplo. La expresión baja el volumen y el brillo antes de los efectos (sus colas siguen) y es una fuente de la MATRIZ.<br>Con CC1 o CC2, la rueda o el soplo pasan a ser sólo expresión (dejan el vibrato y el aftertouch); abajo del todo, no suena.<br>Aparte, el CC74 (el timbre de MPE, que algunos teclados mandan con un mando giratorio) aclara u oscurece siempre las notas: en 64, como son. Vuelve solo al centro al abrir un proyecto o un preset. |
| (sin nombre) | Lo que el teclado envía ahora y lo que hace a la nota: Bend (semitonos que la mueve), la rueda de modulación, la presión (aftertouch, breath o la presión MPE, por el mando Aftertouch) y el vibrato: dónde está dentro de su profundidad, en la última nota que suena. |
| (sin nombre) | Respuesta: qué sigue la fuente Sidechain. Nivel: el volumen de la pista lateral. Graves, Medios, Agudos: sólo esa zona (un bombo, una voz, unos platos). Brillo: lo brillante que es, sea cual sea su volumen. |
| (sin nombre) | Lo que da ahora la fuente Sidechain de la matriz, de 0 a 100 %. |
| (sin nombre) | Sensibilidad: sube o baja la señal lateral antes de seguirla. Con una pista floja, súbela; si la fuente se queda en 100 %, bájala. |
| (sin nombre) | Ataque: lo rápido que sube la fuente Sidechain cuando sube la señal lateral. |
| (sin nombre) | Release: lo rápido que baja la fuente Sidechain cuando baja la señal lateral. |
| (sin nombre) | Los tres LFO: elige cuál ver. El punto marca los que mueven algo en la MATRIZ. Arrastra la ficha de la derecha sobre un mando para conectarlo. |
| tab:GENERADOR | Lo que genera notas: la tonalidad y la detección, los acordes (CHD), el arpegiador y el secuenciador. |
| GENERADOR | Enciende o apaga GENERADOR (el interruptor de su pestaña): apagado, CHD y el arpegiador o secuenciador no actúan y las teclas suenan tal cual (sus propios botones no cambian). El teclado bajo la ventana no depende de él: lo abre y lo cierra el botón del teclado, junto a Deshacer. |
| (sin nombre) | De dónde sale la tonalidad que siguen CHD, el arpegiador, el secuenciador y Ajustar a la escala.<br>MANUAL: la que elijas. Sample: la del sample (por su nombre o por su sonido). MIDI: la de las notas que tocas. Audio externo: la de la pista que llega por la entrada lateral (unos 20 s de música).<br>Una estimación de menos del 60 % de confianza no se aplica: con Fijar la pasas a MANUAL.<br>Con SYNC DAW encendido y el dispositivo MASTER LINK en cualquier pista de Ableton Live (o REANIMA Link delante de Reanima), manda la escala de Live. |
| SYNC DAW | SYNC DAW: la tonalidad sigue a la escala de Ableton Live (la del botón Escala del transporte). Pon el dispositivo MASTER LINK (Max for Live) en cualquier pista MIDI del proyecto, o REANIMA Link en la misma pista, delante de Reanima. Los instala Reanima: en el navegador de Live, Max for Live > Max MIDI Effect.<br>Sin su señal, o con el modo Escala de Live apagado, se usa la de Tonalidad de. Se guarda con el proyecto, no con los presets. |
| Afinación de Live | Afinación de Live: Reanima se afina con tu proyecto de Ableton Live. Si su La es 432 Hz, todo suena a 432.<br>Necesita SYNC DAW encendido y el dispositivo MASTER LINK en una pista MIDI. Sigue el La de la afinación (entre 392 y 494 Hz), no los intervalos de una escala microtonal.<br>Actúa como Fino, en todas las notas, con cualquier motor y también en LOOP. El valor se guarda en el proyecto. |
| (sin nombre) | Tónica de la tonalidad.<br>Con Tonalidad de: MANUAL. |
| (sin nombre) | Escala de la tonalidad (43: mayor, menor, modos, menores armónica y melódica, pentatónicas, blues, bebop, escalas de Europa del Este, Oriente Medio y Japón, simétricas y cromática). Lo que genera el ARP · SEQ queda dentro de ella.<br>Con Tonalidad de: MANUAL (las estimadas son mayor o menor). |
| Ajustar a la escala | Ajustar a la escala: con el ARP · SEQ apagado, las notas que tocas fuera de la escala suenan como la nota de la escala más cercana. Para improvisar sin notas falsas.<br>Con CHD encendido, ajusta las teclas antes de hacer el acorde (las notas propias del acorde no se mueven).<br>No actúa con Tonalidad de: MIDI (salvo con la tonalidad de Live, por SYNC DAW). |
| Ajustar al acorde | Ajustar al acorde: las notas que tocas suenan como la nota más cercana del acorde que suena en Ableton Live. Improvisas y siempre encajas con la canción.<br>Necesita SYNC DAW encendido, el dispositivo MASTER LINK con su pista de acordes elegida, y la canción en marcha.<br>Las notas que ya suenan no cambian con el acorde: el nuevo vale para la siguiente que toques. Sin acorde en ese momento, suenan como sin este botón (o ajustadas a la escala, si lo tienes encendido).<br>Con CHD o ARP · SEQ encendidos no actúa. |
| Fijar | Pasa la tonalidad sugerida a MANUAL (Tonalidad de: MANUAL), para que no cambie. |
| Borrar | Vacía la progresión de acordes. |
| CHD | CHD: cada tecla toca un acorde entero. Desde Do3 las teclas blancas son los grados de la tonalidad en uso (Do3 = I, Re3 = II... Do4 = I una octava más arriba); las negras no suenan. Si2 cambia los botones entre Hold y Latch. De Do2 a La#2, blancas y negras, están los once botones: Mayor, Menor, Sus2, Sus4, Dis, 6, 7, maj7, 9, 11 y 13; al pulsarlos se encienden en el panel y en el teclado de CHD. Las teclas por debajo de Do2 no suenan.<br>Con varias teclas manda la última; al soltarla vuelve la anterior que sigue pulsada.<br>Al cambiar de acorde, las notas que comparten siguen sonando y sólo empiezan las nuevas. |
| (sin nombre) | Tonalidad: el acorde del grado de la tecla en la tonalidad en uso (Re en Do mayor: Re menor). Una tecla fuera de la escala toca un acorde prestado de un modo de la misma tónica (Lab en Do mayor viene de Do menor).<br>Fijo: todas las teclas tocan el tipo elegido. |
| (sin nombre) | Botones del teclado (Do2 a La#2): Hold, el botón actúa mientras mantienes la tecla y al soltarla vuelve lo de antes (con varios tipos pulsados manda el último). Latch, cada pulsación enciende o apaga el botón y se queda así, como un clic en el panel. Con CHD encendido, Si2 en el teclado cambia de uno a otro. |
| Acordes por paso | Acordes por paso: con el ARP · SEQ encendido, CHD va después: cada paso toca un acorde (la tecla elige la nota del paso y CHD la convierte en acorde).<br>Apagado, CHD va antes: el ARP · SEQ arpegia o secuencia el acorde de CHD. |
| Mayor | Fuerza este tipo de acorde en cualquier tecla; pulsado otra vez, vuelve a Auto. En el teclado: Do2 (con CHD encendido). |
| Menor | Fuerza este tipo de acorde en cualquier tecla; pulsado otra vez, vuelve a Auto. En el teclado: Do#2 (con CHD encendido). |
| Sus2 | Fuerza este tipo de acorde en cualquier tecla; pulsado otra vez, vuelve a Auto. En el teclado: Re2 (con CHD encendido). |
| Sus4 | Fuerza este tipo de acorde en cualquier tecla; pulsado otra vez, vuelve a Auto. En el teclado: Re#2 (con CHD encendido). |
| Dis | Fuerza este tipo de acorde en cualquier tecla; pulsado otra vez, vuelve a Auto. En el teclado: Mi2 (con CHD encendido). |
| 6 | 6: añade la sexta (en Tonalidad, la de la escala). En el teclado: Fa2 (con CHD encendido). |
| 7 | 7: añade la séptima (en Tonalidad, la de la escala: la 7 de Sol en Do mayor es Fa; en Fijo, la menor). En el teclado: Fa#2 (con CHD encendido). |
| maj7 | maj7: añade la séptima mayor. En el teclado: Sol2 (con CHD encendido). |
| 9 | 9: añade la novena (en Tonalidad, la de la escala). En el teclado: Sol#2 (con CHD encendido). |
| 11 | 11: añade la oncena (en Tonalidad, la de la escala). En el teclado: La2 (con CHD encendido). |
| 13 | 13: añade la trecena (en Tonalidad, la de la escala). En el teclado: La#2 (con CHD encendido). |
| (sin nombre) | Octava: sube o baja el acorde entero (con su bajo) de una a tres octavas. La nota sigue siendo el mismo grado de la tonalidad; cambia al momento también el acorde que suena. El teclado de CHD lo sigue mostrando donde lo tocas, en la zona de los grados. |
| (sin nombre) | Voicing: cada paso hacia arriba sube una octava la nota más grave; hacia abajo baja la más aguda. Recorre las inversiones del acorde por el registro. |
| Conducción suave | Conducción suave: de los voicings cercanos al elegido, toca el que menos mueve las notas desde el acorde anterior. |
| (sin nombre) | Rasgueo: las notas nuevas del acorde empiezan una tras otra, separadas este tiempo, como en una guitarra. A 0 ms, a la vez. |
| (sin nombre) | Humanizar: pequeños cambios de tiempo y de fuerza en cada nota del acorde, para que no suene a máquina. |
| (sin nombre) | Bajo: añade una nota grave bajo el acorde: la fundamental, la quinta o la nota más grave del acorde (Inversión). |
| (sin nombre) | Octava del bajo: una o dos octavas por debajo del acorde. |
| (sin nombre) | Dirección del rasgueo: de la nota más grave a la más aguda (Arriba) o al revés (Abajo). |
| (sin nombre) | Presets de ARP · SEQ: elige uno y el módulo se enciende con su patrón, modo, estilo o dirección, ritmo, octavas, swing y gate. La tonalidad, Sync, Tempo, Latch y Densidad se quedan como los tengas: las notas siguen tu tonalidad. |
| ◀ | Preset anterior |
| ▶ | Preset siguiente |
| Dado | Dado de ARP · SEQ: un patrón nuevo al azar con su modo, estilo o dirección, ritmo, octavas, swing y gate (arpegios, acordes, tresillos, repeticiones, bajos, melodías, acid, secuencias, polirritmos...). No repite ninguna tirada hasta haber salido todas. Las notas son grados de tu tonalidad; Sync, Tempo, Latch y Densidad se quedan como los tengas. Solo cambia ARP · SEQ (y lo enciende). Deshacer lo recupera. |
| Arp/Seq | Arp/Seq: enciende el arpegiador o el secuenciador. Las teclas ya no suenan tal cual: los pasos tocan notas con ellas, a ritmo. |
| (sin nombre) | Arp: cada paso toca la siguiente nota del acorde que mantienes.<br>Seq: cada paso toca la nota de su carril NOTA, en grados de la tonalidad contados desde la tecla pulsada (la tecla transporta la frase). Con CHD encendido, cada paso toca el acorde entero, movido por sus grados. |
| (sin nombre) | Estilo: el orden del arpegio (arriba, abajo, arriba y abajo, abajo y arriba, como tocas, aleatorio, o el acorde entero en cada paso).<br>Modo Arp. |
| (sin nombre) | Dirección: cómo recorre Seq sus carriles: adelante, atrás, de ida y vuelta (Péndulo) o al azar.<br>Modo Seq. |
| (sin nombre) | Ritmo: la duración de cada paso (1/16 = semicorchea; el punto alarga la mitad, T = tresillo). |
| (sin nombre) | Tempo: DAW sigue el tempo del proyecto (y sus compases con el transporte en marcha). Propio usa BPM propio y empieza al pulsar. |
| (sin nombre) | Octavas: el acorde se repite en esta cantidad de octavas hacia arriba. Los pasos que pasarían de la nota más aguda del MIDI (la 127) quedan en silencio. El arpegio toma hasta 16 teclas a la vez.<br>Modo Arp. |
| (sin nombre) | Swing: retrasa los pasos pares; 0 % recto, 100 % tresillo (shuffle). |
| (sin nombre) | Gate: alarga o acorta todas las notas a la vez, sobre el GATE de cada paso. Más de 100 % une cada nota con la siguiente. |
| (sin nombre) | BPM propio: el tempo con Tempo en Propio. |
| (sin nombre) | Densidad: cuántos pasos suenan, sin cambiar tu dibujo. En el centro, los pasos tal como están. A la izquierda se van quitando, los débiles primero, hasta dejar el más fuerte; a la derecha se añaden, los fuertes primero, hasta que suenan todos.<br>Se puede automatizar. |
| Latch | Latch: las notas siguen sonando al soltar las teclas, hasta que pulses otro acorde. |
| Acordes de Live | Acordes de Live: el arpegiador o el secuenciador toca solo el acorde que suena en Ableton Live, sin mantener teclas. En Seq, la frase sale de la raíz del acorde.<br>Necesita SYNC DAW encendido, el dispositivo MASTER LINK con su pista de acordes elegida, y la canción en marcha.<br>Si tocas teclas, mandan las tuyas; al soltarlas vuelve el acorde de Live. Sin acorde en ese momento, o en pausa, no suena.<br>Mientras toca el acorde de Live, Latch no actúa. |
| Generar | Un patrón nuevo al azar, en la tonalidad: notas del acorde sobre todo. Las longitudes de los carriles se quedan. |
| Borrar | El patrón por defecto: 16 pasos encendidos, la nota de la tecla, velocidad 100, gate 50 %. |
| Guardar... | Guarda el patrón en un archivo (Documentos/Blackpanda/Reanima/Patrones) para usarlo en otros proyectos. |
| Cargar... | Carga un patrón guardado. |
| ARRASTRAR MIDI | Arrastra este botón a una pista MIDI de Ableton: crea un clip con lo que tocaría el patrón, desde el compás 1, con el acorde (Arp) o la tecla (Seq) que pulsaste por última vez (si no, Do mayor). Dura hasta que los carriles vuelven a coincidir (de 1 a 8 compases). Clic: guardarlo como archivo .mid. |
| tab:FX | Los efectos: la cadena MAIN, los buses 1 y 2 en paralelo, y STEP FX debajo. |
| FX | Enciende o apaga FX (el interruptor de su pestaña: la cadena Main y los dos buses): apagado, el sonido pasa limpio al STEP FX y al MASTER. Cruza con un fundido corto, sin clics. |
| (sin nombre) | Nivel de la señal que entra en la cadena MAIN. |
| Dado | Dado de FX: efectos nuevos al azar en Main, Bus 1 y Bus 2, con sus ajustes, mezclas, envíos y orden (pulido, salas, ecos, modulación, saturación cálida o dura, lo-fi, paralelo, dub, ambiente, radio... y Libre: hasta seis efectos repartidos por los dos buses, en cualquier orden). No repite ninguna tirada hasta haber salido todas. Solo cambia FX (y lo enciende), y su nivel no pasa del sonido sin efectos. Deshacer lo recupera. |
| (sin nombre) | Satura o rompe el sonido, con 16 modos. Trabaja sobremuestreada para no ensuciar los agudos. |
| On | Enciende o apaga el efecto de esta ranura. |
| (sin nombre) | Mix: mezcla entre el sonido sin efecto y con efecto. |
| (sin nombre) | Ecualizador de dos bandas para corregir o dar color. |
| (sin nombre) | Espacio y cola, con cinco tipos de sala. |
| (sin nombre) | Elige un efecto para esta ranura. |
| (sin nombre) | Envío: cuánta señal va en paralelo al BUS 1. |
| (sin nombre) | Nivel de salida del BUS 1. |
| → Main | → Main: la salida del BUS 1 pasa después por la cadena MAIN en vez de ir directa a la salida. |
| (sin nombre) | Repeticiones, libres o a tempo del proyecto. |
| (sin nombre) | Envío: cuánta señal va en paralelo al BUS 2. |
| (sin nombre) | Nivel de salida del BUS 2. |
| → Main | → Main: la salida del BUS 2 pasa después por la cadena MAIN en vez de ir directa a la salida. |
| master-valve | La válvula: clic para encenderla o apagarla. El filamento muestra la intensidad elegida (Amount): más caliente y más intensa cuanto más alta, casi blanca al 100 %. Su color dice el circuito: Suave fucsia, Intenso ámbar, Denso verde (apagada, el color queda tenue). El halo de alrededor muestra lo que la válvula está haciendo ahora (los armónicos que añade de verdad): sin nada que la atraviese, no hay halo. Apagada, todo queda frío. |
| (sin nombre) | Amount: cuánta válvula (armónicos, cuerpo, picos redondeados). Hasta un tercio es sutil; al máximo se nota sin llegar a distorsión dura. Actúa más cuanto más alto entra el sonido. En SALIDA es la franja de color bajo «Válvula» (doble clic: 22 %). |
| (sin nombre) | Character: el color de la válvula, con el mismo volumen. Transparent: limpia. Warm: cálida y redonda. Body: además empuja los graves, más cuerpo abajo. |
| (sin nombre) | Output: ganancia después de la válvula y antes del limitador. 0 dB no cambia nada. |
| Válvula | Enciende la válvula de MASTER (también con clic en su dibujo). Entra y sale con un fundido de 30 ms, sin clics; apagada, el sonido pasa limpio. |
| (sin nombre) | Circuito de la válvula. Suave: cálida y discreta. Intenso: más armónicos, cuerpo y densidad con los mismos Amount y Character; respeta los ataques. Denso: dos etapas en serie y una vía saturada en paralelo (con Color): pegado y lleno, entre los dos. |
| (sin nombre) | Color de Denso: qué parte del sonido satura su vía paralela. Graves: el bajo engorda. Plano: todo. Agudos: brillo y aire arriba. Sólo actúa con el circuito Denso. |
| LIMITER | LIMITER (True Peak): ningún pico, tampoco entre muestras, pasa del Techo. Mira 1,5 ms por delante y baja el volumen con suavidad, sin recortar; por debajo del Techo no actúa. Excluye a DIRECT: encender uno apaga el otro. Pulsado otra vez se apaga (sin limitador). |
| DIRECT | DIRECT: todo el MASTER con el menor retraso, para tocar en vivo. Limita como LIMITER pero mirando 0,75 ms por delante, y la válvula pasa a fase mínima: la salida se retrasa cerca de 1 ms en vez de 3 ms. Excluye al LIMITER: encender uno apaga el otro. Pulsado otra vez se apaga (sin limitador). |
| master-meters | Entrada: lo que llega a la etapa MASTER (su 0 dB sale a -4 dBFS si nada actúa). El medidor de SALIDA muestra lo que sale.<br>Salida: el pico real, entre muestras incluido, que sale (dBTP), con la línea del techo.<br>Reducción: cuánto baja el limitador ahora.<br>CLIP se enciende si la salida pasa de 0 dBTP y se apaga solo 10 s después del último pico. Clic para apagarlo antes. |
| (sin nombre) | Techo: lo más alto que sale, en dBTP (pico real). -1 dBTP evita recortes al convertir a MP3, AAC o streaming. |
| (sin nombre) | Tipo de distorsión: cada modo tiene su carácter. |
| (sin nombre) | Cantidad de distorsión. |
| (sin nombre) | Desplaza la señal antes de distorsionar, para un carácter asimétrico. |
| (sin nombre) | Filtro antes o después de la distorsión, o apagado. |
| (sin nombre) | Tipo del filtro: grave, banda o agudo. |
| (sin nombre) | Frecuencia del filtro. |
| (sin nombre) | Resonancia del filtro. |
| (sin nombre) | Presets de STEP FX: elige uno y STEP FX se enciende con sus tres carriles. Inicio se queda como lo tengas. |
| Dado | Dado de STEP FX: tres carriles nuevos al azar con sentido rítmico (gates, bombeo, filtros en secuencia, stutter, envíos de eco y reverb, paneo, lo-fi, subidas, texturas, polirritmos...). No repite ninguna tirada hasta haber salido todas. Solo cambia STEP FX (y lo enciende); Inicio se queda como lo tengas. Deshacer lo recupera. |
| (sin nombre) | Desde dónde cuentan los pasos. Transporte: los compases de la canción (con el DAW parado, como Libre). Cada nota: vuelven al primer paso con cada nota que tocas. Libre: un reloj propio que no se reinicia. |
| (sin nombre) | Profundidad: cuánto se aleja el efecto de neutro en cada paso (0: nada; 100 %: lo dibujado). |
| (sin nombre) | Deslizar: de un paso al siguiente, el cambio de golpe (0) o deslizando durante todo el paso. |
| (sin nombre) | Swing: cada segundo paso empieza más tarde (0: recto; al máximo, a tres cuartos, 75 %). |
| (sin nombre) | Ataque: la parte del paso que tarda el efecto en entrar desde neutro (0: de golpe). |
| (sin nombre) | Mantener: la parte del paso que el efecto se queda entero antes de la Caída (al máximo: todo el paso). |
| (sin nombre) | Caída: la parte del paso que tarda el efecto en volver a neutro tras Mantener (0: de golpe). |
| Generar | Pasos nuevos al azar en los tres carriles, según el efecto de cada uno (una puerta para Volumen, subidas y bajadas para el filtro...). |
| Borrar | Los tres carriles como al principio: Paso bajo y Volumen sin hacer nada, el tercero apagado, y el pad XY sin destinos. |
| Valor | Arrastrar sobre los pasos dibuja su valor: cuánto actúa el efecto. |
| Duración | Arrastrar sobre los pasos dibuja su duración: la parte del paso en la que actúa el efecto (el resto, neutro). |
| Ligado | Un clic en un paso lo liga al siguiente: no vuelve a empezar (sin ataque nuevo) y su valor desliza hasta el del siguiente. |
| Deshacer | Deshace el último cambio: un mando, un preset, una tirada del dado, una edición del sample, un sample cargado, los patrones de ARP · SEQ y STEP FX, los cortes de Slice o SYNC DAW. |
| Rehacer | Vuelve a hacer lo deshecho. |
| ? | Ayuda: el tour de bienvenida, la guía rápida, la guía de cada página, el calibrado del teclado MIDI y el registro de errores (un punto rojo avisa de que hay una incidencia nueva). Con una guía abierta, la cierra. |
| Teclado | Muestra u oculta el teclado bajo la ventana: un teclado de sampler que puedes tocar con el ratón y que enseña las notas que suenan. Con CHD encendido muestra los botones de acorde y los grados. Se recuerda para todos los proyectos. |
| (sin nombre) | Volumen general, después de los efectos y antes de MASTER (en SALIDA). Empieza en -6 dB para dejar sitio a acordes y efectos. El medidor de SALIDA muestra lo que sale de verdad, después de MASTER, en dBFS; el limitador de MASTER baja los picos hasta su Techo, sin recortar. |
| (sin nombre) | Lo que sale de verdad de Reanima: la señal final, después de MASTER (válvula, Output y limitador), en dBFS, la misma que recibe tu DAW. La barra clara es el pico real (true peak, entre muestras, como pide la norma BS.1770) y la línea encima guarda el más alto 2 s. La barra sólida es el nivel RMS de los últimos 300 ms. El piloto rojo de arriba se enciende si un pico pasa de 0 dBFS y se apaga solo 10 s después. Abajo: el pico real más alto (dBTP) y la sonoridad de los últimos 3 s (LUFS, como EBU R128). Clic: pone a cero el pico más alto y apaga los pilotos. |
| tuner | Afinador de la salida (A = 440 Hz), en notación americana. Una nota: su nombre (A3, C#4...). Varias notas: el acorde y su grado en la tonalidad (Am7 · vi7). El color dice la afinación: verde afinado (hasta 5 cents), amarillo un poco desviado (hasta 15), naranja más (hasta 30) y rojo muy desviado. Sin una nota clara (ruido, percusión), no muestra nada. |
| (sin nombre) | Stereo Width: abre o cierra el estéreo sin tocar el centro (Mid/Side). 100 %: el sonido tal cual, sin ningún cambio. 0 %: mono. Más de 100 %: más ancho, hasta 150 %. La suma en mono no cambia nunca. Va antes de Graves mono, que deja el bajo en mono por ancho que sea. La barra de fase, bajo Mono, mide la correlación de la salida: verde a la derecha, seguro en mono; rojo a la izquierda, se cancela al sumar a mono. |
| (sin nombre) | Graves mono: por debajo de esta frecuencia el sonido sale en mono, para que los graves suenen sólidos y no se cancelen en mono. 0 lo desactiva. |
| Mono | Mono: suma los dos canales en uno, después de los efectos. Para comprobar cómo suena en mono o centrar el sonido. |
| corr-bar | Correlación de fase de la salida (L y R), de -1 a +1 con el 0 en el centro. Verde, a la derecha: los dos lados van juntos (+1 es mono): seguro al sumar a mono. Ámbar, cerca de 0: lados muy distintos (o un lado solo), estéreo muy abierto. Rojo, a la izquierda: los lados van en contra; sumado a mono se cancela parte del sonido. Mide lo que sale de verdad: lo que dejan Stereo Width, Graves mono y Mono, y MASTER. En silencio se apaga. |
| Válvula | Enciende la válvula de MASTER (también con clic en su dibujo). Entra y sale con un fundido de 30 ms, sin clics; apagada, el sonido pasa limpio. La franja de abajo es su Amount (arrástrala); su color dice el circuito: Suave fucsia, Intenso ámbar, Denso verde. |
| valve-amount | Amount de la válvula, de 0 a 100 %: arrastra a lo largo de la franja (con Mayús, fino), o usa la rueda; doble clic la deja en 22 %. Es el mismo mando que Amount en el panel de MASTER. Su color dice el circuito: Suave fucsia, Intenso ámbar, Denso verde; tenue con la válvula apagada. |
| MASTER | Abre el MASTER completo encima de la página: la válvula (Amount, Character, Output, Circuito, Color), el limitador (LIMITER o DIRECT) con sus medidores y el Techo. Se cierra con el engranaje, ✕, Esc o un clic fuera. |
| 100 % | Tamaño de la ventana. También puedes arrastrar la esquina inferior derecha, o hacer doble clic en la barra de la ventana para ponerla a la altura máxima (otro doble clic: el tamaño de antes). Se recuerda para la próxima vez. |
| chdKeys | Teclado: tócalo con el ratón como un teclado de sampler. En naranja lo que suena (más tenue si lo sostiene el pedal); con borde y punto cian las teclas que llegan (MIDI, el host o el ratón). Con CHD encendido, Do2 a La#2 son los botones de acorde (violeta cuando actúan), Si2 cambia Hold/Latch y desde Do3 las teclas blancas son los grados de la tonalidad. Se muestra u oculta con el botón del teclado, junto a Deshacer. |
| ◀ | Muestra una octava más grave. Se ilumina si suena una nota a la izquierda, fuera de la vista. |
| ▶ | Muestra una octava más aguda. Se ilumina si suena una nota a la derecha, fuera de la vista. |
| ✕ cerrar | Cierra el MASTER (también con Esc o con un clic fuera). |
| (sin nombre) | La velocidad más baja que manda tu teclado al tocar lo más suave que puedes (Calibrar la encuentra). Lo que esté por debajo suena como esa. |
| (sin nombre) | La velocidad más alta que manda tu teclado al tocar lo más fuerte que puedes. Por encima, todo suena al máximo: si tu teclado no llega a 127, bájala para alcanzar el máximo de Reanima. |
| (sin nombre) | Suave (a la izquierda): tocando flojo ya suena fuerte, para teclados duros. Dura (a la derecha): cuesta más llegar al fuerte, más control en lo suave. En el centro, recta. |
| (sin nombre) | La velocidad con la que suena tu nota más suave. |
| (sin nombre) | La velocidad con la que suena tu nota más fuerte. |
| (sin nombre) | Por debajo de esta presión no hay aftertouch: evita que apoyar el dedo ya module. |
| (sin nombre) | La presión a la que el aftertouch llega al máximo. Si tu teclado cuesta, bájala. |
| (sin nombre) | Suave: responde antes. Dura: más recorrido en la presión ligera. |
| Calibrado activo | Apagado: el teclado llega tal cual, sin curva ni rangos (para comparar). |
| Lineal | Curva recta: lo que tocas es lo que suena. |
| Suave | Para teclados duros o si tocas flojo: menos esfuerzo para sonar fuerte. |
| Dura | Para teclados ligeros: más control en lo suave, el fuerte cuesta más. |
| Fija | Todas las notas con la misma fuerza (100), como un órgano. |
| Restablecer | Sin calibrar: el teclado tal cual, curva recta y rangos completos. |
| Calibrar velocidad... | Calibración guiada: toca 5 notas lo más suave que puedas y luego 5 lo más fuerte; Reanima ajusta el rango a tu teclado. |
| Calibrar presión... | Mantén pulsada una tecla y apriétala a fondo durante 4 segundos: Reanima ajusta la presión máxima a tu teclado. |
| Perfiles | Guarda este calibrado con el nombre de tu teclado, o carga el de otro. |
| Cerrar | Cierra el calibrado (Esc). Lo ajustado ya está guardado. |
| Anterior | Paso anterior (flecha izquierda). |
| Siguiente | Paso siguiente (flecha derecha). |
| Cerrar | Cierra la guía (Esc). No cambia nada del proyecto. |
| No volver a mostrar este tour (en ninguna instancia) | Marcado, el tour no volverá a abrirse solo en ninguna instancia de Reanima en este ordenador. Siempre puedes verlo desde el botón ? de arriba. |
| 1 · Fundamentos | Salta a este nivel. No hace falta completar los anteriores. |
| 2 · Práctica | Salta a este nivel. No hace falta completar los anteriores. |
| 3 · Avanzado | Salta a este nivel. No hace falta completar los anteriores. |

## 4. Recorridos

### bienvenida (15 pasos)

| # | Nivel | Título | Texto | Pruébalo | Resultado | Para empezar |
|---|---|---|---|---|---|---|
| 1 |  | Bienvenido a Reanima | Cada sample tiene un alma, y Reanima la trae de vuelta convertida en un instrumento. En un minuto: dónde está cada cosa. Puedes cerrar este tour cuando quieras; el botón ? lo vuelve a abrir. |  |  |  |
| 2 |  | Presets y dado | Los presets por categorías y por etiquetas que se aplican a tu sample, ♥ FAVS con tus favoritos, el disquete para guardar y el dado para un sonido al azar, con su riesgo (Suave, Musical, Salvaje) a la izquierda. |  |  |  |
| 3 |  | Tu sample | Cargar, el explorador de samples (carpeta), el nombre y la nota del sample, y Snap a C para afinarlo al Do. Con MASTER LINK en tu proyecto de Ableton Live sale además Clip de Live, que carga el clip de audio seleccionado. |  |  |  |
| 4 |  | Tonalidad | La tonalidad en uso, siempre a la vista. Un clic para cambiar tónica y escala, SYNC DAW o abrir su panel en GENERADOR. |  |  |  |
| 5 |  | El motor | Seis formas de rehacer el sample: A · Reconstrucción, B · Reenvolvente, C · Resíntesis, D · Híbrido, E · Granular y F · Drone Maker. Sugerido dice cuál se acerca más a tu sample, y Auto lo pone solo al cargar. |  |  |  |
| 6 |  | SONIDO | SONIDO: la onda del sample, el motor, el timbre, la envolvente y la voz. Aquí se decide cómo suena. |  |  |  |
| 7 |  | Editar | Convierte la onda en el editor del sample, en esta misma página: recorta, funde y haz bucles sin tocar el archivo original. Otro clic vuelve a la onda. |  |  |  |
| 8 |  | MOVIMIENTO | MOVIMIENTO: el filtro, ENV 2, los tres LFO, la MATRIZ, las macros y la expresión de tu teclado. Arrastra una ficha de la MATRIZ sobre un mando para conectarla. |  |  |  |
| 9 |  | LFO 1 · 2 · 3 | Los tres LFO en un solo bloque: sus pestañas eligen cuál ver. Un punto marca los que mueven algo en la MATRIZ. |  |  |  |
| 10 |  | MATRIZ | Conecta lo que se mueve (LFO, velocidad, ruedas, azar...) con lo que quieres mover: las conexiones en uso, una fila libre y todas las fuentes. El ⚙ junto a Sidechain abre sus ajustes. |  |  |  |
| 11 |  | GENERADOR | GENERADOR: la tonalidad y lo que se detecta, los acordes (CHD) y el arpegiador o secuenciador. Con CHD encendido, el teclado de abajo enseña sus botones y grados. |  |  |  |
| 12 |  | FX | FX: la cadena MAIN y dos buses en paralelo, en columnas; el editor del efecto se abre en su ranura. |  |  |  |
| 13 |  | STEP FX | Tres carriles de pasos que mueven a ritmo filtros, volumen, panorama, color, modulación, repeticiones, ecos y reverb. Arriba, su interruptor, Inicio y los patrones; a la derecha, el pad XY. |  |  |  |
| 14 |  | SALIDA | Volumen (empieza en -6 dB), su medidor y el afinador (su color dice si está afinado), Stereo Width, Graves mono y Mono, y bajo los tres la barra de fase. Debajo, MASTER: la válvula (su color dice el circuito) y el limitador, LIMITER o DIRECT; el engranaje junto a MASTER abre todos sus mandos. El porcentaje cambia el tamaño de la ventana. |  |  |  |
| 15 |  | Cómo seguir | ? abre la Guía rápida (tu primer sonido, haciendo), la guía de cada página el calibrado de tu teclado MIDI y el Modo día (fondo claro). El interruptor junto al nombre de MOVIMIENTO, GENERADOR y FX apaga esa parte (sus controles siguen funcionando). Deshacer recupera cualquier cambio; el botón del teclado abre el teclado bajo la ventana. |  |  |  |

### guia rapida (12 pasos)

| # | Nivel | Título | Texto | Pruébalo | Resultado | Para empezar |
|---|---|---|---|---|---|---|
| 1 |  | Guía rápida: tu primer sonido | Once pasos cortos, cada uno con algo que hacer y lo que vas a oír. Esc la cierra; las flechas avanzan. |  |  |  |
| 2 |  | 1 · Toca | Reanima empieza con un sample de demostración y el motor A, que lo toca tal cual. | toca unas notas en tu teclado MIDI o en el clip del DAW. | oyes el sample afinado en cada tecla. |  |
| 3 |  | 2 · Trae tu sample | Cargar abre un archivo; también puedes arrastrarlo sobre la ventana, abrir el explorador (carpeta) o, con MASTER LINK en Live, pulsar Clip de Live. Reanima detecta su nota, su envolvente y si es un loop. | carga un sonido de una sola nota y activa Snap a C. | el nombre y la nota aparecen junto a Cargar y el teclado queda en tono. |  |
| 4 |  | 3 · Elige dónde empieza | En SONIDO, la línea INICIO de la onda marca el punto del sample donde empieza cada nota. | arrastra la pestaña INICIO hasta justo antes del golpe. | la nota arranca sin el silencio ni el ruido del principio. |  |
| 5 |  | 4 · Elige el motor | Seis formas de rehacer el sample, de la más natural (A) a la más creativa (F). Sugerido, a la derecha, dice cuál se acerca más a tu sample. | cambia el motor a D y luego a F y toca la misma nota. | D conserva el golpe y estira el resto; F lo convierte en un drone continuo. |  |
| 6 |  | 5 · Dale forma | Ataque, Decay, Sustain y Release deciden cómo vive cada nota. | vuelve al motor A, sube Release y toca notas cortas. | las notas se apagan despacio al soltarlas. Detectado lo devuelve al original. |  |
| 7 |  | 6 · Hazlo real | TIMBRE imita cómo responde un instrumento: más oscuro tocando suave y el gesto de tocar (Mecanismo). | sube Mecanismo al 50 %. | oyes el golpe de tecla o de púa al pulsar y al soltar. |  |
| 8 |  | 7 · Hazlo grande | Voces y Detune engordan cada nota con copias desafinadas. | sube Voces a 5 y toca un acorde. | el sonido se ensancha como un pad. |  |
| 9 |  | 8 · Muévelo | En MOVIMIENTO, los LFO y envolventes mueven lo que conectes. Basta con arrastrar. | enciende el FILTRO (On) y arrastra la ficha LFO 1 de la MATRIZ sobre su mando Frecuencia. | el filtro se abre y se cierra solo; la conexión aparece en la MATRIZ. |  |
| 10 |  | 9 · Dale espacio | FX tiene una cadena MAIN y dos buses en paralelo; al final de todo, MASTER (en SALIDA). | elige Reverb en la primera ranura de MAIN. | el sonido gana espacio. |  |
| 11 |  | 10 · Ábrelo | Stereo Width, en SALIDA, abre o cierra el estéreo sin tocar el centro; la barra de debajo dice si el sonido aguanta en mono (verde) o se cancela (rojo). | sube Stereo Width a 130 % y mira la barra. | el sonido se abre a los lados y la barra se acerca al centro, sin pasar a rojo. |  |
| 12 |  | 11 · Guarda | Un preset guarda tu sonido con su sample, o solo sus parámetros para usarlos con otros samples. El proyecto del DAW también guarda el sample: se abre igual en otro ordenador. | pulsa el disquete (guardar), ponle un nombre y deja marcada la versión con parámetros + sample. | tu sonido aparece en TUS PRESETS, en el menú de presets. |  |

### guia SONIDO (29 pasos)

| # | Nivel | Título | Texto | Pruébalo | Resultado | Para empezar |
|---|---|---|---|---|---|---|
| 1 | Fundamentos | Tu sample | Todo Reanima parte de un solo sample: lo analiza (nota, envolvente, si es un loop) y lo convierte en un instrumento. Una instancia nueva trae uno de demostración para practicar. | pulsa Cargar, o arrastra un WAV, AIFF, FLAC, MP3 u OGG sobre la forma de onda. | el nombre y la nota detectada aparecen junto a Cargar, y la forma de onda se redibuja. | un sonido de una sola nota, sin nada más detrás. |
| 2 | Fundamentos | Clip de Live | Carga el clip de audio seleccionado en Ableton Live sin arrastrarlo: sólo el trozo que usa el clip y, si tiene warp, con su tempo en BPM original. El botón sale junto a la carpeta cuando el dispositivo MASTER LINK está en una pista MIDI del proyecto; no pide SYNC DAW. | arrastra MASTER LINK a una pista MIDI (navegador de Live: Max for Live > Max MIDI Effect), selecciona un clip de audio y pulsa Clip de Live. | Reanima analiza ese trozo como un sample nuevo. | recorta antes el clip en Live: lo que quede fuera no se carga. |
| 3 | Fundamentos | La forma de onda | Muestra el sample y lo que haces con él: la línea INICIO, la curva de tu envolvente (naranja) y, mientras tocas, por dónde va cada nota. | arrastra la pestaña INICIO un poco a la derecha y toca una nota. | la nota empieza más tarde dentro del sample, sin su golpe inicial. | deja INICIO justo antes del golpe. |
| 4 | Fundamentos | El motor | Elige cómo se rehace el sample. Cada motor enseña sólo los mandos que usa, así que el panel MOTOR cambia al elegir otro. Sugerido es el que más se acerca a tu sample: un clic lo pone. Con Auto, cada sample nuevo ya viene con él. | toca una nota con el motor A y luego la misma con el D y con el C. | A suena como el original; D conserva el golpe y estira el resto; C suena más sintético. | A · Reconstrucción. |
| 5 | Fundamentos | La envolvente | Ataque, Decay, Sustain y Release deciden cómo entra, cae, se mantiene y se apaga cada nota. Empiezan en los valores que Reanima detectó en el sample. | sube Release y toca notas cortas. | cada nota se apaga más despacio al soltar la tecla. Detectado lo devuelve todo al original. | cambia un mando cada vez. |
| 6 | Fundamentos | Sustain: Natural o Sostenido | Natural deja caer la nota como en el sample (pianos, plucks). Sostenido la mantiene mientras pulsas, como un sintetizador (pads, leads). | elige Sostenido y mantén una tecla. | la nota sigue sonando mientras la mantienes, al nivel de Sustain. |  |
| 7 | Fundamentos | El editor del sample | Editar, a la izquierda de la onda, la convierte en el editor: aquí se edita el audio del sample, sin tocar nunca el archivo original. La rueda acerca y aleja; con Mayús se desplaza. Otro clic en Editar vuelve a la onda. | arrastra sobre el principio del sonido. | queda una zona seleccionada, lista para recortar, borrar o copiar. | acerca con la rueda antes de seleccionar con precisión. |
| 8 | Fundamentos | Cortar y pegar | Las herramientas trabajan sobre la selección, como en un editor de texto, también entre samples distintos. | selecciona el silencio del principio y pulsa Borrar. | la nota empieza antes al tocar: ya no hay hueco. |  |
| 9 | Fundamentos | Deshacer y Rehacer | Recuperan cualquier cambio: una edición, un mando, un preset, una tirada del dado, un sample cargado o un patrón. | pulsa Deshacer. | vuelve lo que borraste. | edita sin miedo. |
| 10 | Fundamentos | Recorte y nivel | Final y los fundidos recortan el sample sin editarlo (motores A a D; en LOOP, INICIO y FINAL son la Ventana); Ganancia y Normalizar ajustan su nivel antes de todo. Auto Gain iguala el volumen de cualquier sample o de cada trozo. | sube Fundido entrada a 5 ms. | desaparece el clic al empezar una nota a mitad de un sonido. |  |
| 11 | Práctica | Warp: lejos de la nota original | Al tocar lejos de la nota del sample, Re-Pitch acelera y acorta como un sampler clásico; Tonos y Textura mantienen la duración. | elige Tonos y toca una octava por encima de la nota del sample. | la nota dura lo mismo que la original y conserva su timbre, sin efecto ardilla. | Tonos para notas con tono claro; Textura para pads, acordes y ruidos. |
| 12 | Práctica | Modo ADSR: Remodelar o Sintetizador | Remodelar respeta el carácter del sample y sólo cambia su forma. Sintetizador lo vuelve un tono plano que tu ADSR modela desde cero. | con un sample de piano, cambia a Sintetizador y mantén una nota. | la nota deja de caer y se sostiene plana, como un órgano o un sinte. | Remodelar. |
| 13 | Práctica | Golpe | En el motor A, un Ataque más rápido que el del sample necesita una pegada que el sample no tiene: Golpe la crea. | con el motor A y un sample suave, baja Ataque al mínimo y sube Golpe. | la nota arranca con un clic de pegada que antes no tenía. |  |
| 14 | Práctica | TIMBRE: tocar como un instrumento | Brillo y Apagado imitan cómo responde un instrumento real a la fuerza y al soltar. Mecanismo añade el gesto grabado de uno: macillo, púa, arco, tecla o soplo. | sube Mecanismo al 50 % y prueba varios tipos en el menú del título TIMBRE. | oyes el golpe de tecla o de púa al pulsar y al soltar; » marca el que mejor encaja con tu sample. | Piano real para pianos y eléctricos; Piano para plucks y sintes. |
| 15 | Práctica | Voz y afinación | Poly toca acordes; Mono y Legato, una nota con Glide. Voces y Detune engordan cada nota con copias desafinadas. | sube Voces a 5 y Detune a 25 % y toca un acorde. | el sonido se ensancha y engorda, como un pad de sintetizador. | para un bajo o un lead: Mono con Glide de unos 80 ms. |
| 16 | Práctica | LOOP y Slice | El botón ONE SHOT / LOOP del título MOTOR cambia entre tocar el sample como nota o como loop. En LOOP, Normal lo sigue a tempo y Slice reparte sus golpes por el teclado. | carga un loop de batería, pon LOOP y Modo loop en Slice, y toca desde Do3 hacia arriba. | cada tecla toca un golpe del loop. | Cortes en Rejilla 1/16 para baterías cuadradas; Transitorios para ritmos sueltos. |
| 17 | Práctica | Fundidos y nivel de la selección | A diferencia de los mandos de RECORTE Y NIVEL, estas herramientas escriben el cambio en el audio de la selección. | selecciona el final del sonido y pulsa Fundido ↘. | la cola se apaga suave en vez de cortarse. | fundidos cortos en los cortes, largos en las colas. |
| 18 | Práctica | Bucle | Repite una zona del sample mientras sostienes la nota, como un sampler clásico (motor A). | enciende On, mantén una nota y mueve Fin bucle. | la nota se mantiene repitiendo la zona entre las dos líneas verdes. | una zona estable del sonido y Cruce de 30 a 60 ms. |
| 19 | Práctica | Envolvente de pitch | Desplaza el tono al empezar la nota y lo devuelve a su sitio: la base de un 808 o de un tom. | pon Pitch env. en +12 st y toca una nota grave. | cada nota cae de tono al principio, como un bombo 808. | +12 st y unos 120 ms. |
| 20 | Práctica | Orden de los trozos y exportar | Con LOOP en Slice, la tira muestra qué trozo toca cada tecla. EXPORTAR ▾ lleva lo que suena, con todo el proceso: Remuestrear lo carga como sample nuevo para seguir transformándolo; arrastrado a una pista de audio, te llevas el sonido. | abre EXPORTAR ▾ y elige Remuestrear. | lo que sonaba pasa a ser el sample; Deshacer trae el de antes. | con Mayúsculas y LOOP en Slice, arrástralo a una pista MIDI: un clip que toca los trozos en el orden de la tira. |
| 21 | Avanzado | Motores B y D: la parte sostenida | Con Sustain Sostenido, B y D pasan del sample a una parte que lo mantiene vivo: Loop, Granular o Freeze. Fundido y Mezcla deciden cómo entra; Movimiento le da el color cambiante del sample. | con el motor B y Sostenido, mantén una nota y cambia entre Loop, Granular y Freeze. | la cola sostenida cambia de carácter: estable, granulada o congelada. | Granular con Movimiento al 50 % para cuerdas y pianos. |
| 22 | Avanzado | Motor D: tono, golpe y ruido | El motor D separa el sample en lo que tiene nota, lo que golpea y lo que es aire o roce, cada parte con su volumen. Con las tres a 0 dB suena el sample. | elige el motor D con un sample pulsado y baja Tono al mínimo. | quedan sólo la púa o el macillo y el roce, sin la nota. | Golpe en Tono original para tocar lejos de la nota del sample sin que el ataque cambie. |
| 23 | Avanzado | Motor E: la nube de granos | El motor E deshace el sample en granos. Posición elige de dónde salen; Densidad, Grano y Spray, cómo es la nube; Deriva, si avanza por el sample. | elige el motor E, mantén una nota y mueve Posición. | la textura cambia según la parte del sample de la que salen los granos. | Coherente encendido para bajos y notas limpias. |
| 24 | Avanzado | Motor F: Drone Maker | El motor F lee el sample muy despacio (Estirar, hasta x1000) y lo vuelve un drone. El panel DRONE MAKER lo esculpe: Armónicos, Tono/ruido, octavas y quinta, y un filtro que se dibuja. | elige el motor F, mantén un acorde y sube -1 oct y Quinta. | un drone continuo con más cuerpo abajo y una quinta encima. | Estirar x8 a x50 para un drone que aún respira. |
| 25 | Avanzado | Oír todo, nota o golpe | Para ajustar Mecanismo de oído: escucha todo, sólo la nota o sólo el gesto. No se guarda con el proyecto. | púlsalo hasta que diga Oír golpe y toca una nota. | oyes sólo el gesto de Mecanismo, sin la nota. | vuelve a Oír todo antes de seguir. |
| 26 | Avanzado | Vida en cada nota | Variación hace cada repetición algo distinta; Respiración mueve despacio la nota mantenida; Vida, en el motor A, la mueve como se movía el sample; Textura mezcla granos del propio sample. | sube Variación al 20 % y repite la misma nota. | las repeticiones dejan de sonar idénticas. |  |
| 27 | Avanzado | Color lo-fi | Bits y Muestreo ensucian el sonido como un sampler antiguo. | baja Bits a 8. | aparece un grano digital áspero, sobre todo en las colas. | Bits 12 y Muestreo 2x para un color de sampler clásico. |
| 28 | Avanzado | Bucle sin costura | Escribe en el audio el fundido cruzado del bucle, para que el salto no se oiga en ningún motor. | con el bucle activo, púlsalo y escucha una nota larga. | el punto de repetición deja de notarse. | ajusta antes Inicio bucle y Fin bucle a una zona estable. |
| 29 | Avanzado | Cruces por cero | Mueve los bordes de la selección al cruce por cero más cercano, para que los cortes no hagan clic. | selecciona una zona y púlsalo antes de Borrar o Cortar. | los bordes se desplazan un poco y el corte suena limpio. |  |

### guia MOVIMIENTO (22 pasos)

| # | Nivel | Título | Texto | Pruébalo | Resultado | Para empezar |
|---|---|---|---|---|---|---|
| 1 | Fundamentos | El filtro | Cada nota pasa por su propio filtro. Quita o realza frecuencias; la curva de arriba dibuja su respuesta real. | pulsa On y gira Frecuencia hacia la izquierda mientras tocas. | el sonido se oscurece y la curva baja. | Lowpass, 24 dB, Clean. |
| 2 | Fundamentos | Frecuencia y Resonancia | Frecuencia es el punto de corte; Resonancia realza lo que queda junto a él. | sube Resonancia al 60 % y barre Frecuencia. | un silbido sigue al barrido, el sonido clásico de un sintetizador. | Frecuencia sobre 2 kHz y Resonancia 20 %. |
| 3 | Fundamentos | ENV 2 | Una segunda envolvente para mover el filtro (con Env 2 →) o cualquier destino de la MATRIZ. | baja el Sustain de ENV 2 y sube Env 2 → en el filtro. | cada nota abre el filtro y lo vuelve a cerrar. | Ataque corto, Decay de unos 300 ms y Sustain bajo. |
| 4 | Fundamentos | LFO | Tres osciladores lentos que mueven lo que conectes. Solos no hacen nada: hay que conectarlos. Las pestañas 1 · 2 · 3 eligen cuál ves; un punto marca los que ya mueven algo. | arrastra la ficha LFO 1 de la MATRIZ sobre el mando Frecuencia del FILTRO. | los mandos que puede mover se marcan en verde; al soltar, el filtro se mueve solo y la conexión aparece en la MATRIZ. |  |
| 5 | Fundamentos | La matriz | Hasta dieciséis conexiones entre algo que se mueve (Fuente) y algo que quieres mover (Destino), con su Cantidad. Enseña las que están en uso y una fila libre; arriba, todas las fuentes, para arrastrarlas sobre un mando. |  |  | rellena la fila libre; al usarla aparece otra. |
| 6 | Fundamentos | Fuente | Lo que mueve: los LFO y envolventes, tu forma de tocar (Velocidad, Nota, ruedas, presión, Expresión), las macros, un valor al azar por nota u otra pista (Sidechain). | elige LFO 1 en la fila libre. | la fila queda lista; falta decir qué mueve. |  |
| 7 | Fundamentos | Destino y Cantidad | El destino es el parámetro que se mueve; la Cantidad, cuánto y en qué sentido. | elige Tono y sube la Cantidad al 2 %. | la nota vibra al ritmo del LFO 1: un vibrato. | cantidades pequeñas: un 2 % de Tono ya es medio semitono. |
| 8 | Práctica | Keytrack | Hace que el corte siga a la nota, para que las agudas no suenen apagadas ni las graves chillonas. | con un Lowpass cerrado, sube Keytrack a 100 % y toca en todo el teclado. | las notas agudas suenan igual de abiertas que las graves. | 50 %. |
| 9 | Práctica | Macros | Cuatro mandos libres para controlar varias cosas con un gesto, desde Reanima o desde un controlador del DAW. | arrastra el número 1 del título MACROS sobre Frecuencia y gira Macro 1. | Macro 1 abre y cierra el filtro. | un macro para el brillo y otro para el espacio. |
| 10 | Práctica | Expresión MIDI | Lo que tu teclado aporta además de las notas: rueda de pitch, rueda de modulación (vibrato), presión y el pedal de expresión. | mueve la rueda de modulación mientras tocas. | los medidores RUEDA y VIBRATO se mueven y la nota vibra. | Bend 2 st; CC de expresión en CC11 salvo que tu pedal use otro. |
| 11 | Práctica | Drive y Morph | Drive satura la entrada del filtro (con un Circuito distinto de Clean); Morph/DJ recorre tipos, de grave a agudo o vocales. | elige el tipo Vowel y mueve Morph/DJ. | el sonido pasa de una vocal a otra, como si hablara. | Drive de 3 a 6 dB para dar cuerpo. |
| 12 | Práctica | Receta: wah | Env 2 → Frecuencia filtro: cada nota abre el filtro y se cierra. Necesita el filtro encendido. | en la fila libre: Env 2, Frecuencia filtro, Cantidad 30 %. | cada nota hace «uau». | filtro Lowpass con la Frecuencia baja. |
| 13 | Práctica | Receta: dinámica | Velocidad → Frecuencia filtro: tocar fuerte abre el sonido. | en la fila libre: Velocidad, Frecuencia filtro, Cantidad 25 %. | las notas fuertes suenan más brillantes que las suaves. |  |
| 14 | Práctica | Clic derecho | Un clic derecho en un mando enseña sus conexiones (con su cantidad y Quitar); en una fila, su cantidad y Quitar. | haz clic derecho en el mando Frecuencia del FILTRO. | aparece la lista de lo que lo mueve. |  |
| 15 | Avanzado | Follower | El propio volumen del sonido mueve el corte: los golpes lo abren y las colas lo cierran. | sube Follower y toca unas notas fuertes y otras suaves. | las fuertes salen más brillantes que las suaves. | Fol. ataque 5 ms y Fol. release 100 ms. |
| 16 | Avanzado | Armónico | Un filtro que trabaja sobre los armónicos de la nota tocada: los realza o los atenúa sin perder afinación ni volumen. | elige Armónico, Realce +9 dB y mueve Frecuencia mientras tocas. | cambia el color de la nota como si cambiara de instrumento, sin desafinar. | Keytrack 100 %; Pares/impares 0 % para un sonido hueco. |
| 17 | Avanzado | Dry/Wet | Mezcla el sonido filtrado con el original: por debajo del 100 % filtras en paralelo y conservas cuerpo. | con un Highpass alto, baja Dry/Wet al 50 %. | vuelve el cuerpo del sonido sin perder el brillo añadido. |  |
| 18 | Avanzado | LFO Deriva | La forma Deriva es un movimiento lento y aleatorio, distinto en cada nota, como la afinación de un instrumento real o un analógico. | pon LFO 1 en Deriva a 0,5 Hz y conéctalo en la MATRIZ a Tono fino con poca Cantidad. | las notas mantenidas se mueven muy poco y suenan menos estáticas. |  |
| 19 | Avanzado | Un macro, varios destinos | La misma fuente en varias filas mueve varias cosas a la vez: un gesto, un cambio grande y controlado. | pon Macro 1 en dos filas: Frecuencia filtro (+) y Volumen (-). | Macro 1 abre el filtro sin que el sonido suba de volumen. |  |
| 20 | Avanzado | Sidechain | Otra pista del DAW mueve el sonido. Elige la pista en el panel de entrada lateral del DAW; el ⚙ junto a la ficha Sidechain de la MATRIZ abre sus ajustes, y Respuesta decide qué escucha de ella. | pon Sidechain → Volumen con Cantidad -50 % y un bombo en la entrada lateral. | el sonido baja con cada golpe de bombo (bombeo). | Respuesta en Graves para seguir un bombo. |
| 21 | Avanzado | Aleatorio y Expresión | Aleatorio da un valor nuevo en cada nota; Expresión sigue a tu pedal (o a lo que elijas en CC de expresión). | pon Aleatorio → Corte con Cantidad 30 %. | cada nota sale con un brillo distinto. |  |
| 22 | Avanzado | Modular la modulación | Una fila puede cambiar la velocidad de los LFO 1 y 2. | Mod Wheel → Vel. LFO 1, con LFO 1 → Tono en otra fila. | el vibrato se acelera al subir la rueda. |  |

### guia GENERADOR (19 pasos)

| # | Nivel | Título | Texto | Pruébalo | Resultado | Para empezar |
|---|---|---|---|---|---|---|
| 1 | Fundamentos | La tonalidad | Arriba, de dónde sale la tonalidad; en DETECCIÓN, la que está en uso y lo que dicen el sample, tus notas y la entrada lateral, con lo seguras que son. CHD, el arpegiador, el secuenciador y Ajustar a la escala la siguen. |  |  | mira qué dice de tu sample. |
| 2 | Fundamentos | De dónde sale | Puedes elegirla en MANUAL o dejar que Reanima la estime del sample, de lo que tocas o de otra pista. | elige Sample con un sample cuyo nombre diga su tonalidad (por ejemplo «_Cm»). | la tonalidad en uso pasa a la del nombre del archivo. | sin tonalidad en el nombre, mejor MANUAL. |
| 3 | Fundamentos | Acordes con una tecla | Con CHD encendido, cada tecla toca un acorde de la tonalidad en uso. DETECCIÓN dice qué tocas y qué acorde genera. | enciende CHD y toca Re con Do mayor en uso. | suena Re menor (Re-Fa-La): el acorde de ese grado. | sube 7 para la cuatriada. |
| 4 | Fundamentos | El teclado de CHD | El teclado bajo la ventana (lo abre y lo cierra su botón de la cabecera) cambia con CHD encendido: Do2 a La#2 son los botones de acorde, en violeta cuando actúan; Si2 cambia Hold/Latch; desde Do3 las teclas blancas son los grados. En naranja lo que suena, con CHD, el arpegio o la secuencia (más tenue si lo sostiene el pedal), siempre en la zona de los grados aunque Octava lo suba o lo baje; con borde blanco las teclas que llegan por MIDI. Se toca también con el ratón. Con CHD apagado es un teclado de sampler normal. | con el teclado abierto y CHD encendido, haz clic en Re3. | se iluminan Re, Fa y La en naranja y Re3 con borde blanco: Re menor. | las flechas mueven la vista una octava; se iluminan si algo suena fuera. |
| 5 | Fundamentos | El arpegiador | Con Arp/Seq encendido, las teclas ya no suenan tal cual: los pasos tocan notas con ellas, a ritmo. | enciende Arp/Seq y mantén Do-Mi-Sol. | las tres notas suenan una tras otra, en el orden de Estilo. | con Latch el acorde sigue al soltar. |
| 6 | Fundamentos | Los carriles | Cada fila cambia algo de cada paso: si suena, su nota, octava, velocidad, duración, probabilidad y repeticiones. Clic o arrastre sobre las casillas; doble clic vuelve al valor por defecto. | apaga algunos pasos en PASO. | el patrón deja silencios; el recuadro naranja marca el paso que suena. |  |
| 7 | Práctica | Presets y dado | El menú del título trae 200 patrones por categorías (100 de arpegiador y 100 de secuenciador); las flechas los recorren y el dado crea uno nuevo. Las notas siguen tu tonalidad; Tempo, Latch y Densidad se quedan como los tengas. | elige un preset del menú y mantén un acorde. | el módulo se enciende y toca ese patrón en tu tonalidad. |  |
| 8 | Práctica | Ajustar a la escala | Con el ARP · SEQ apagado, corrige las notas que tocas a la escala en uso. | con Do mayor en MANUAL, enciéndelo y toca las teclas negras. | suenan como las blancas más cercanas: no hay notas fuera de la escala. |  |
| 9 | Práctica | Ajustar al acorde | Lleva las notas que tocas a las del acorde que suena en Ableton Live, por el dispositivo MASTER LINK. Con CHD o ARP · SEQ encendidos no actúa. | con SYNC DAW encendido y la pista de acordes elegida en MASTER LINK, enciéndelo, dale al play en Live y toca cualquier tecla. | cada nota encaja con el acorde de ese momento; las que ya suenan no se mueven. |  |
| 10 | Práctica | Acordes de Live | El arpegiador o el secuenciador toca el acorde que suena en Ableton Live, sin mantener teclas, por el dispositivo MASTER LINK. Si tocas, mandan tus teclas. | con SYNC DAW encendido y la pista de acordes elegida en MASTER LINK, enciende ARP · SEQ y Acordes de Live, y dale al play en Live. | el arpegio cambia solo con cada acorde; en pausa o sin acorde, calla. |  |
| 11 | Práctica | Afinación de Live | Afina Reanima con el La de tu proyecto de Ableton Live (por ejemplo, 432 Hz), por el dispositivo MASTER LINK. | en un proyecto con otra afinación, enciende SYNC DAW y Afinación de Live, y toca una nota. | suena afinada con el resto del proyecto, y la última línea de TONALIDAD dice el La en uso. |  |
| 12 | Práctica | Receta: la tonalidad de tu canción | Con Tonalidad de en MIDI, Reanima escucha lo que tocas; cuando la estimación pasa del 60 %, se usa. | elige MIDI y toca unos compases de los acordes de tu tema. | la tonalidad en uso aparece en cuanto la estimación es segura; Fijar la deja quieta. | unas 16 notas bastan. |
| 13 | Práctica | Voicing y rasgueo | Voicing reparte el acorde por el registro (inversiones); Conducción suave elige el que menos se mueve. Rasgueo separa las notas como una guitarra y Humanizar les quita la rigidez. | con CHD encendido, gira Voicing mientras mantienes una tecla. | el acorde sube o baja nota a nota sin cambiar de nombre. |  |
| 14 | Práctica | La escala de Live | Con SYNC DAW y el dispositivo MASTER LINK en cualquier pista MIDI (o REANIMA Link delante de Reanima), la tonalidad sigue a la escala del transporte de Ableton Live. | arrastra MASTER LINK a una pista MIDI (navegador de Live: Max for Live > Max MIDI Effect; pide Max for Live), enciende SYNC DAW y cambia la escala de Live. | la tonalidad en uso cambia con ella y dice «la de Live». | sin señal, se usa la de Tonalidad de. |
| 15 | Práctica | El acorde y la progresión | Mientras mantienes tres notas o más, TOCAS dice qué acorde es y su grado en la tonalidad. PROGRESIÓN guarda los últimos ocho. | toca Do, Lam, Fa y Sol. | la progresión muestra I – vi – IV – V. |  |
| 16 | Práctica | Receta: una frase con el secuenciador | En modo Seq, el patrón es una frase en grados de la tonalidad que la tecla pulsada transporta. Con CHD, la frase la toca el acorde entero. | pon Modo en Seq, pulsa Generar y mantén una tecla. | suena una frase en la tonalidad; otra tecla la transporta. | baja Densidad para frases con más silencios. |
| 17 | Avanzado | La tonalidad de otra pista | Con Tonalidad de en Audio externo, Reanima estima la tonalidad de la pista que llega por la entrada lateral (en Ableton, el panel Sidechain del dispositivo). Necesita unos 20 s de música con notas. | elige Audio externo y una pista de acordes o bajo como entrada lateral; dale al Play. | tras unos 20 s, la tonalidad estimada pasa a usarse. | las baterías no dicen tonalidad. |
| 18 | Avanzado | Carriles de distinta longitud | Cada carril tiene su longitud (el menú «16 pasos»): carriles de 5 y 3 pasos tardan 15 en volver a coincidir (polirritmo). El dado de cada carril sólo cambia ese carril. | pon PASO en 5 pasos. | el patrón se desplaza sobre el compás y tarda más en repetirse. |  |
| 19 | Avanzado | Llevar el patrón al DAW | ARRASTRAR MIDI crea un clip con lo que tocaría el patrón; Guardar... lo guarda para otros proyectos. | arrastra ARRASTRAR MIDI a una pista MIDI. | aparece un clip con la frase, desde el compás 1. |  |

### guia FX (20 pasos)

| # | Nivel | Título | Texto | Pruébalo | Resultado | Para empezar |
|---|---|---|---|---|---|---|
| 1 | Fundamentos | Tres cadenas | MAIN procesa todo el sonido, de arriba abajo. BUS 1 y BUS 2 reciben una copia en paralelo (con su Envío). |  |  | empieza poniendo efectos sólo en MAIN. |
| 2 | Fundamentos | Elige un efecto | Cada ranura tiene un menú de efectos, un On y una barra Mix. Al pulsarla, sus mandos se abren dentro de la ranura. | elige Reverb en la primera ranura de MAIN. | el sonido gana espacio y la ranura enseña los mandos de la reverb. |  |
| 3 | Fundamentos | STEP FX | Bajo las cadenas, tres carriles de pasos que mueven efectos sobre todo lo que suena, después de FX y antes de MASTER. Al encenderlo no cambia nada: los carriles empiezan en neutro. | enciende STEP FX, pulsa Generar y mantén un acorde. | el acorde se abre y se cierra con el filtro y se corta a ritmo con Volumen. |  |
| 4 | Fundamentos | Dibujar los pasos | Arrastra sobre las casillas de un carril para dibujar; doble clic devuelve un paso a neutro. La barra sale del punto donde el efecto no hace nada: arriba para Paso bajo, Paso banda, Muesca, Pico y Volumen, abajo para los demás, el centro para Panorama, Tono y Anchura. | con Volumen en un carril, baja a cero un paso de cada dos. | el sonido se corta a semicorcheas; el recuadro naranja marca el paso que suena. |  |
| 5 | Fundamentos | Presets y dado | El menú del título trae 250 presets por categorías; las flechas los recorren y el dado crea tres carriles nuevos. Inicio se queda como lo tengas. | elige un preset del menú y toca. | STEP FX se enciende con sus tres carriles. |  |
| 6 | Práctica | Buses en paralelo | Un efecto en un bus suena junto al sonido original, no en su lugar: ideal para ecos y reverbs. | pon un Delay en BUS 1 y sube su Envío. | el eco suena detrás y el sonido sigue delante. | Envío 20-30 %. |
| 7 | Práctica | Reordenar | El orden cambia el sonido: una distorsión antes de la reverb no suena igual que después. | arrastra la ranura 2 por su asa ⋮⋮ encima de la 1. | los efectos cambian de orden y el sonido cambia con ellos. | Distorsión → EQ → Compresor → Delay → Reverb. |
| 8 | Práctica | El dado de FX | Crea una cadena nueva en MAIN y los buses, con sus ajustes, envíos y orden; a veces Libre, con hasta seis efectos. Su nivel no pasa del sonido sin efectos y Deshacer la recupera. | pulsa el dado de FX y toca un acorde. | cambian los efectos y su orden; el volumen no se dispara. |  |
| 9 | Práctica | Inicio | Transporte: los pasos siguen los compases de la canción (con el DAW parado, van como Libre). Cada nota: vuelven al primer paso con cada nota. Libre: un reloj propio. | pon Cada nota y toca notas sueltas. | cada nota empieza el patrón desde el principio. |  |
| 10 | Práctica | Efecto, ritmo y longitud | En la cabecera de cada carril: el efecto, en grupos (filtros, con Vocal; Volumen, Panorama y Anchura; color: Distorsión, Excitador, Bitcrusher, Downsampler y Anillo; modulación: Chorus, Flanger, Phaser y Tono; tiempo: Repetidor, Reverse, Frenado, Congelar y Media vel.; envíos: Delay, Eco tiempo, Eco realim. y Reverb), el Ritmo de cada paso y cuántos pasos suenan antes de volver al primero. | pon un carril en Delay con dos pasos arriba. | en esos pasos lo que suena se manda al delay y repite; el resto queda seco. |  |
| 11 | Avanzado | Phase Distortion | Dobla la fase del propio sonido. Auto-PM: brillo y mordida que siguen a la nota. Retardo modulado: un roce más oscuro y vivo. | pon Phase Distortion en MAIN y sube Drive mientras tocas. | la nota gana armónicos sin sonar a distorsión de guitarra. | Auto-PM con Drive bajo para dar vida a un pad. |
| 12 | Avanzado | Splitters | Dividen la señal en bandas (graves y agudos, tres bandas, o centro y lados) para que los efectos siguientes traten sólo una parte. | pon Splitter L/H y después una Distorsión, con sólo los agudos en Procesar. | los agudos se ensucian y los graves quedan limpios. |  |
| 13 | Avanzado | Bus → Main | Con → Main, la salida del bus pasa también por MAIN: un compresor en MAIN trata todo junto. | enciéndelo con un Compresor en MAIN. | el eco del bus también se comprime con el resto. |  |
| 14 | Avanzado | Impronta | Colorea el sonido con el espectro de otra pista (la entrada lateral). Sin entrada lateral, el sonido pasa igual. | pon Impronta en MAIN y lleva una voz a la entrada lateral. | tus notas toman el color de la voz. | Color con Profundidad 50-70 %; Bandas 16. |
| 15 | Avanzado | Sin exceso | Cada efecto suma volumen y quita claridad. Apágalos de uno en uno a volumen parecido: si el sonido con efectos sólo gana por sonar más fuerte, sobra algo. | apaga un efecto con On. | si no lo echas de menos, quítalo. |  |
| 16 | Avanzado | Profundidad y Deslizar | Profundidad escala lo dibujado (0: nada; al máximo, tal cual). Deslizar pasa de un paso al siguiente deslizando en vez de saltar. | dibuja un filtro con saltos grandes y sube Deslizar. | el filtro barre en vez de saltar. |  |
| 17 | Avanzado | Swing y envolvente | Swing retrasa cada segundo paso (al máximo, a tres cuartos). Ataque, Mantener y Caída dan forma al efecto dentro de cada paso: entra desde neutro, se queda y vuelve a neutro. | con Volumen a cero en todos los pasos, sube Ataque al máximo. | cada paso empieza sonando y se va apagando: una puerta que respira. |  |
| 18 | Avanzado | Duración y Ligado | Con los botones de abajo eliges qué dibujas. Duración: la parte de cada paso en la que actúa el efecto. Ligado: un clic une un paso con el siguiente; no vuelve a empezar y su valor desliza hasta el del siguiente. | pulsa Ligado y haz clic en un paso de un filtro. | ese paso barre hasta el valor del siguiente, sin salto. |  |
| 19 | Avanzado | OPS y pad XY | OPS, en cada carril: invertir, al revés, desplazar y duplicar los pasos. El pad XY mueve dos destinos por eje (Profundidad, Deslizar o Swing de un carril, o la Mezcla de todo STEP FX); se automatiza como XY: X y XY: Y. | pon Mezcla en Y y baja el punto del pad. | STEP FX se mezcla con el sonido seco hasta desaparecer. |  |
| 20 | Avanzado | Carriles de distinta longitud | Con longitudes distintas (por ejemplo 16 y 12), los carriles se desplazan entre sí y el resultado tarda más en repetirse. | pon el filtro en 16 pasos y Volumen en 12. | la combinación cambia en cada compás y vuelve a coincidir a los tres. |  |

### guia SALIDA Y MASTER (8 pasos)

| # | Nivel | Título | Texto | Pruébalo | Resultado | Para empezar |
|---|---|---|---|---|---|---|
| 1 | Fundamentos | SALIDA | La columna de la derecha, siempre a la vista: el volumen final de Reanima con su medidor y el afinador, Stereo Width, Graves mono y Mono, con la barra de fase bajo los tres. Debajo, el resumen de MASTER y el tamaño de la ventana. | toca fuerte y mira el medidor. | el medidor marca lo que sale de verdad (pico real y LUFS); si vive pegado al Techo, baja Volumen. | Volumen empieza en -6 dB: deja margen. |
| 2 | Fundamentos | El afinador | Bajo el medidor dice qué suena en notación americana (A3, C#4) y, con varias notas, el acorde y su grado (Am7 · vi7). Su color es la afinación, con La a 440 Hz: verde afinado, amarillo un poco desviado, naranja más y rojo muy desviado. | toca una nota y luego un acorde. | el afinador dice la nota y después el acorde; con Fino en 30 ct pasa de verde a naranja. | Verde: hasta 5 cents. |
| 3 | Fundamentos | MASTER | Lo último por lo que pasa todo: una válvula opcional, Output y un limitador que impide que nada pase del Techo. El engranaje junto a MASTER abre todos sus mandos sobre la página; el engranaje, Esc o un clic fuera lo cierran. | toca un acorde fuerte y mira el medidor REDUCCIÓN. | si el sonido llega al Techo, la barra muestra cuánto lo baja el limitador. | LIMITER encendido y Techo a -1 dBTP. |
| 4 | Práctica | La válvula | Añade armónicos y cuerpo a todo el sonido. Suave es discreta; Intenso, más densa; Denso, pegado y lleno, con su Color. El halo del dibujo muestra lo que está haciendo. En SALIDA, la franja de color bajo «Válvula» es su Amount: arrástrala; doble clic, 22 %. | haz clic en la válvula y arrastra su franja (o Amount) hasta el 60 %. | el sonido gana cuerpo y calor; el filamento se calienta. | Suave, Character Warm, Amount 20-40 %. |
| 5 | Práctica | Stereo Width y su barra | Stereo Width abre o cierra el estéreo sin tocar el centro: 100 % es el sonido tal cual, 0 % mono, hasta 150 % más ancho. La barra de fase, bajo los tres (Width, Graves mono y Mono), mide lo que dejan: a la derecha en verde, seguro en mono; cerca del centro en ámbar, muy abierto; a la izquierda en rojo, se cancela al sumar a mono. | con Voces a 5 y Detune alto, sube Stereo Width a 140 % y mira la barra. | el sonido se abre a los lados y la barra se acerca al centro; si se va a la izquierda, bájalo. | 100 %: el sonido tal cual. Más de 120 %, comprueba en mono. |
| 6 | Práctica | Graves mono y Mono | Graves mono junta en el centro los graves por debajo de su frecuencia, para que el bajo no baile en estéreo; Mono suma todo en una sola señal. | con Voces a 5 y Detune alto, sube Graves mono a 150 Hz. | los graves quedan firmes en el centro y los agudos siguen anchos. | 120-200 Hz para bajos y pads. |
| 7 | Avanzado | LIMITER o DIRECT | El limitador tiene dos modos que se excluyen: LIMITER (True Peak, mira 1,5 ms por delante) o DIRECT, todo el MASTER rápido para tocar en vivo (cerca de 1 ms de retardo). Pulsa el encendido otra vez para dejarlo sin limitador: con la válvula también apagada, MASTER no añade retardo. | enciende DIRECT y toca: LIMITER se apaga solo. | lo que tocas responde antes; el Techo se sigue respetando. | LIMITER para exportar; DIRECT para tocar. |
| 8 | Avanzado | El tamaño de la ventana | El porcentaje de abajo cambia el tamaño, del 80 % al 200 %. También puedes arrastrar la esquina inferior derecha, o hacer doble clic en la barra de la ventana para ponerla a la altura máxima. Se recuerda para la próxima vez. | elige 125 % en el menú del porcentaje. | la ventana crece y todo se ve más grande, sin cambiar de sitio. |  |

