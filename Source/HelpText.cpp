#include "HelpText.h"
#include "FxRack.h"

// The tooltips (30-11-2026 review). One voice for all of them:
// - what the control does, what it changes in the sound and, where it helps, when to use it; two or three sentences;
// - the names as they are on screen (Sustain Sostenido, Ataque, Golpe...);
// - where a control only acts in some engines or modes, the last line says so ("Motores B y D, con Sustain
//   Sostenido."), always in those words;
// - nothing the code does not do. The manuals (docs/manual) go deeper and cite these texts; the map of which text
//   belongs to which control is docs/manual/ayuda_integrada.md (made by docs/manual/extraer_ayuda.py).
namespace
{
const char* controlHelp (int index)
{
    using namespace P;

    switch (index)
    {
        // MOTOR
        case Engine:        return "Cómo rehace Reanima tu sample.\n"
                                   "A · Reconstrucción: el sample tal cual; si tu envolvente pide más de lo que tiene, lo completa. El más natural.\n"
                                   "B · Reenvolvente: lo estira con granos para que siga tu envolvente.\n"
                                   "C · Resíntesis: lo rehace con senos y ruido.\n"
                                   "D · Híbrido: como B, pero conserva el golpe original.\n"
                                   "E · Granular: una nube de granos.\n"
                                   "F · Drone Maker: lo estira hasta mil veces y lo vuelve un drone.";
        case SustainType:   return "Natural: la nota cae como en el sample, como un piano con el pedal pisado.\n"
                                   "Sostenido: la nota se mantiene mientras pulsas la tecla, como un sintetizador (Caída sus. no actúa).\n"
                                   "Motores A, B, C y D.";
        case SustainMode:   return "Con qué se mantiene la nota cuando el sample ya no da más.\n"
                                   "Loop: un bucle sin costuras. Granular: granos del sample que se mueven. Freeze: un instante congelado que respira.\n"
                                   "Motores B y D, con Sustain Sostenido o Modo ADSR Sintetizador (en Natural no se llega a oír).";
        case Stretch:       return "Estira o encoge el sample para que el ataque y el decay duren lo que marcan Ataque y Decay, sin cambiar la afinación. "
                                   "Apagado, la envolvente sólo cambia el volumen. Sólo se nota si tu envolvente es distinta de la detectada.\n"
                                   "Motores B, C y D.";
        case Flatten:       return "Quita los altibajos de volumen del sample antes de aplicar tu envolvente: a 0 % respeta su forma, a 100 % queda plano. "
                                   "Súbelo si el sample tiene trémolo o golpes que no quieres repetir.\n"
                                   "Motores B, C y D.";
        case GrainMs:       return "Duración de cada grano. Corto suena más granulado; largo, más suave.\n"
                                   "Motores B, D y E (en B y D se nota sobre todo con Sustain Sostenido).";
        case Spray:         return "Cuánto se dispersan los granos alrededor de su posición. Más Spray, sonido más difuso.\n"
                                   "Motor E; en B y D, con Modo sustain Granular.";
        case GranSpeed:     return "A qué velocidad y en qué sentido avanzan los granos mientras suena la nota: a 0 se quedan quietos (congelado), "
                                   "a +100 % avanzan como el sample, en negativo retroceden.\n"
                                   "Motor E; en B y D, con Modo sustain Granular.";
        case Breath:        return "Un vaivén lento de volumen y afinación en la nota mantenida, como el arco o el aliento de un músico.\n"
                                   "Motores A, B, C y D, con Sustain Sostenido o Modo ADSR Sintetizador.";
        case TransientMs:   return "Cuánto dura el golpe original que se conserva al principio de la nota, antes de los senos.\n"
                                   "Motor C.";
        case TransientGain: return "Golpe: el volumen de lo que golpea en el sample (el macillo, la púa, el ataque). Súbelo para más pegada, bájalo para una "
                                   "entrada más suave. En el motor D son todos los golpes del sample, y al mínimo desaparecen; en el C, el principio de la nota.\n"
                                   "Motores C y D.";
        case ToneGain:      return "Tono: el volumen de lo que tiene nota en el sample, separado de sus golpes y de su ruido. A 0 dB, como en el sample; al mínimo, desaparece.\n"
                                   "Motor D.";
        case AirGain:       return "Ruido: el volumen del aire, el roce y el soplido del sample, separados de la nota. A 0 dB, como en el sample; al mínimo, desaparece.\n"
                                   "Motores D y F.";
        case HitPitch:      return "Golpe al transponer: qué hace el golpe al tocar otra nota. Sigue la nota: más agudo y corto hacia arriba, como en un sampler clásico. "
                                   "Tono original: suena igual en todo el teclado y sólo cambia la nota; se nota sobre todo en púas, teclas y percusión con nota.\n"
                                   "Motor D. Atenuado si el sample no tiene golpes.";
        case StartPos:      return "Dónde empieza a sonar la nota dentro del sample. También se arrastra la línea INICIO de la forma de onda. "
                                   "Pásalo del golpe para quitarle el ataque a un sonido.";
        case Reverse:       return "Toca el sample al revés. Reanima vuelve a analizarlo y pone la envolvente en los valores detectados.";
        case Transpose:     return "Sube o baja la afinación en semitonos (±48).";
        case Fine:          return "Afinación fina, en centésimas de semitono (±100).";
        case SnapC:         return "Afina el sample al Do más cercano a su nota (un La2 sube a Do3), para que el teclado quede en tono. "
                                   "Si no se detecta la nota, usa la del nombre del archivo («Piano_C4»). "
                                   "Es tu preferencia: se queda aunque cambies de preset o uses el dado.";
        case Bits:          return "Resolución del sonido. A 24 no cambia nada; cuanto más baja, más sucio y digital. Prueba 12 para un sampler de los 80.";
        case Downsample:    return "Muestreo: baja la frecuencia de muestreo para un color lo-fi (1x no cambia nada). "
                                   "Suena igual a cualquier frecuencia del proyecto.";
        case Variation:     return "Hace cada nota algo distinta en afinación, volumen y brillo, para que las repeticiones no suenen idénticas. "
                                   "No toca el ataque ni la envolvente.\n"
                                   "Motores A, B, C y D.";
        case GrainMix:      return "Textura: mezcla una nube de granos del propio sample con la nota, sin cambiar de motor. Sigue a la nota y a tu envolvente.\n"
                                   "Motores A, B, C y D.";
        case GrainFade:     return "Cuánto tarda la nota en pasar del sample a su parte sostenida (Loop, Granular o Freeze), con un fundido de potencia constante.\n"
                                   "Motores B y D.";
        case GrainBlend:    return "Cuánta parte sostenida hay al final de ese fundido. Por debajo del 100 % sigue sonando también el sample.\n"
                                   "Motores B y D.";
        case SustainMotion: return "La nota mantenida cambia de color como lo hacía el sample en ese momento (un piano que se oscurece, una cuerda que se abre) "
                                   "en vez de quedarse en un color fijo. Sólo cambia el timbre, nunca el volumen. A 0, color fijo.\n"
                                   "Motores B y D, con Sustain Sostenido.";
        case Partials:      return "Cuántos senos rehacen el sonido. Menos suena más simple y gasta menos CPU.\n"
                                   "Motor C.";
        case NoiseLevel:    return "Volumen de la parte de ruido del sonido: aire, roce, soplido.\n"
                                   "Motor C.";
        case WarpMode:      return "Qué pasa al tocar lejos de la nota del sample.\n"
                                   "Re-Pitch: sampler clásico; más agudo, más rápido y más corto.\n"
                                   "Tonos: misma duración y mismo timbre. Para notas con tono claro (voces, vientos, cuerdas, bajos, teclas). "
                                   "Si el sample es un acorde o no tiene un tono estable, Reanima usa Textura y el menú dice «Tonos → Textura».\n"
                                   "Textura: misma duración; el timbre sube y baja con la nota. Para pads, acordes y ruidos.\n"
                                   "En el motor E sólo actúa mientras la nube avanza (Deriva distinta de 0).";

        // Engine E
        case GrainPos:      return "De qué punto del sample salen los granos (motor E) o desde dónde lee el drone (motor F), sin contar los silencios del "
                                   "principio y del final. La zona GRANULAR o DRONE de la forma de onda lo muestra.\n"
                                   "Motores E y F.";
        case GrainDensity:  return "Granos que nacen por segundo. Pocos suenan a partículas sueltas; muchos, a una nube continua.\n"
                                   "Motor E.";
        case GrainPitch:    return "Pitch aleat.: cada grano se desafina al azar hasta estos semitonos, arriba o abajo. Da brillo y movimiento.\n"
                                   "Motor E.";
        case GrainReverse:  return "Al revés: qué parte de los granos suena al revés.\n"
                                   "Motor E.";
        case BedLife:       return "Vida: cuánto se mueve la nota mantenida. En el centro, como siempre. A la derecha se mueve como se movía el propio sample "
                                   "(su volumen por zonas y su afinación), cada vez más y sin repetirse; a la izquierda, más quieta. No cambia el volumen de la nota.\n"
                                   "Motor A.";
        case GrainShape:    return "Forma: la forma de cada grano. En el centro, la de siempre. A la izquierda, granos redondos y una nube más lisa; a la derecha, "
                                   "granos que golpean y se apagan, como una cuerda pulsada. No cambia el volumen de la nube.\n"
                                   "Motor E.";
        case NewEngines:    return "Motores nuevos: los motores B, C, D y F como se hacen desde diciembre de 2026 (la nota larga más limpia, los armónicos "
                                   "seguidos por todo el sonido, el tono, el golpe y el ruido por separado). Los proyectos y presets guardados antes se abren con esto apagado y suenan como sonaban: enciéndelo para oírlos con los de ahora.";
        case GrainWidth:    return "Ancho granos: cuánto se reparten los granos por el estéreo.\n"
                                   "Motor E.";
        case GrainCoherent: return "Coloca los granos a un número entero de periodos de la nota, para que se sumen en fase: la nota suena entera y limpia "
                                   "(un bajo deja de sonar a ruido) a cambio de menos nube. Necesita un sample con nota; no afecta a los granos con Pitch aleat. o Al revés. "
                                   "Al cargar un sample con una nota clara se enciende solo.\n"
                                   "Motor E.";
        case GrainSync:     return "Ritmo: los granos nacen a tempo del DAW (1/4, 1/8, tresillos...) en lugar de según la Densidad. "
                                   "Libre: según la Densidad, con algo de azar.\n"
                                   "Motor E.";

        // Engine F
        case DroneStretch:  return "Cuántas veces más despacio se lee el sample: a x1 avanza a su velocidad; a x1000, un segundo dura más de un cuarto de hora. "
                                   "No actúa con Congelar.\n"
                                   "Motor F.";
        case DroneFreeze:   return "Detiene la lectura: el drone se queda en un solo instante del sonido.\n"
                                   "Motor F.";
        case DroneSize:     return "Tamaño de cada trozo que analiza el drone. Pequeño conserva movimiento y suena más áspero; grande, más liso y difuminado. "
                                   "A 96 kHz o más, el mayor se limita a 0,7 s.\n"
                                   "Motor F.";
        case DroneWidth:    return "Estéreo: a 0, los dos canales comparten fase y el drone suena igual en mono; a 100 %, son independientes y muy anchos.\n"
                                   "Motor F.";
        case DroneHarm:     return "Deja sólo los armónicos de la nota del sample (si tiene una nota clara): convierte ruidos y texturas en un drone afinado.\n"
                                   "Motor F.";
        case DroneHarmWidth: return "Ancho arm.: anchura de cada armónico que deja Armónicos, en cents. Estrecho suena puro y cristalino; ancho, más natural.\n"
                                    "Motor F, con Armónicos por encima de 0.";
        case DroneTonal:    return "Tono/ruido: hacia la derecha deja sólo lo tonal; hacia la izquierda, sólo el ruido. En el centro no cambia nada.\n"
                                   "Motor F.";
        case DroneSpread:   return "Ensancha cada pico del espectro: el drone se vuelve más difuso, como un coro o el viento.\n"
                                   "Motor F.";
        case DroneSub2:     return "Añade una copia dos octavas por debajo. El volumen total se mantiene.\nMotor F.";
        case DroneSub1:     return "Añade una copia una octava por debajo. El volumen total se mantiene.\nMotor F.";
        case DroneFifth:    return "Añade una copia una quinta por encima. El volumen total se mantiene.\nMotor F.";
        case DroneUp1:      return "Añade una copia una octava por encima (con +2 oct, el efecto shimmer). El volumen total se mantiene.\nMotor F.";
        case DroneUp2:      return "Añade una copia dos octavas por encima. El volumen total se mantiene.\nMotor F.";
        case DroneShift:    return "Desplazar: mueve todas las frecuencias los mismos hercios. Rompe la relación entre armónicos: suena metálico e inarmónico.\n"
                                   "Motor F.";
        case DroneFollow:   return "Seguir: el color del drone cambia como cambiaba el del sample (un piano que se oscurece, una voz que abre y cierra), "
                                   "despacio, para que respire sin perder la calma. Se suma al filtro dibujado. A 0, color fijo.\n"
                                   "Motor F.";
        case DroneCurveOn:  return "Enciende el filtro dibujado: dibuja con el ratón cuánto suena cada frecuencia en el panel DRONE MAKER.\n"
                                   "Motor F.";

        // LOOP (One shot / Loop)
        case PlayMode:      return "ONE SHOT: el sample suena como una nota, con el motor elegido.\n"
                                   "LOOP: el sample suena como un loop a tempo (Normal) o cortado en trozos, uno por tecla (Slice). "
                                   "Al cargar un sample se elige solo cuando está claro que es un loop.";
        case LoopKind:      return "Normal: el loop entero en bucle, ajustado al tempo; las teclas sólo cambian su tono (Do3 = tono original).\n"
                                   "Slice: el loop cortado en trozos; cada tecla desde Primera nota toca uno, a su velocidad original.";
        case LoopWarp:      return "Warp: el tempo marca la duración y la tecla marca el tono, cada uno por su lado. "
                                   "Apagado, como un sampler clásico: más agudo, más rápido.";
        case LoopSync:      return "Tempo DAW: el loop se estira o se encoge para seguir el tempo del proyecto. Apagado, conserva su tempo original.\n"
                                   "Con Warp encendido.";
        case LoopBeats:     return "Duración musical del loop. Auto usa la detectada (por el nombre, la duración o el ritmo). "
                                   "Corrígela si el loop va al doble o a la mitad de tempo.";
        case LoopBpm:       return "BPM original del loop. En 0 (Auto) usa el detectado. Escríbelo si el loop no sigue bien el tempo del proyecto.";
        case LoopAlgo:      return "Calidad: cómo se estira el loop con Warp (en su tono y tempo originales suena igual con todas).\n"
                                   "Auto: Beats si es rítmico, Complex si no.\n"
                                   "Beats: cada golpe intacto en su sitio. Baterías.\n"
                                   "Complex: melodías, acordes y mezclas, con poca CPU.\n"
                                   "Complex Pro: conserva los formantes al transponer (voces); en bajos, mejor Complex.\n"
                                   "Rubber Band: más pegada en golpes y guitarras; tarda un segundo o dos en prepararse y mientras suena Complex.";
        case LoopPlay:      return "Play: el loop suena con el Play del DAW, alineado al compás, y se para con él; las teclas sólo cambian su tono. "
                                   "Sin Warp o sin «Tempo del host», va a su propia velocidad. "
                                   "Apagado, suena mientras mantienes una tecla.\n"
                                   "LOOP Normal.";
        case LoopWinLen:    return "Ventana: toca sólo una parte del loop, de 1/32 a 4 compases, en bucle y a tempo. Completo: el loop entero. "
                                   "Arrastra la ventana sobre la forma de onda para moverla; en el editor (Editar, en SONIDO), sus bordes son INICIO y FINAL.\n"
                                   "LOOP Normal.";
        case LoopWinPos:    return "Dónde empieza la Ventana, en tiempos desde el principio del loop. Al arrastrarla se pega a semicorcheas (Alt: libre).\n"
                                   "LOOP Normal, con una Ventana elegida.";
        case LoopHitEnv:    return "Por golpe: la ENVOLVENTE, ENV 2 y TIMBRE vuelven a empezar en cada golpe del loop (Normal) o en cada trozo (Slice), "
                                   "así dan forma a cada golpe en vez de al loop entero. Los golpes son los cortes que marca Sensibilidad.";
        case SliceBy:       return "Cortes: dónde se corta el loop en Slice.\n"
                                   "Transitorios: en cada golpe detectado (Sensibilidad decide cuántos).\n"
                                   "Rejilla: en partes iguales (División).\n"
                                   "MANUAL: tus marcadores (doble clic en la onda añade o quita; arrastra para mover).";
        case SliceDivision: return "Tamaño de cada trozo con Cortes en Rejilla: 1/16 da cuatro trozos por tiempo. Cada corte se adelanta al golpe más cercano "
                                   "para no partir un ataque.";
        case SliceSensitivity: return "Más alto corta también en los golpes suaves (más trozos); más bajo, sólo en los fuertes.\n"
                                      "Con Cortes en Transitorios.";
        case SliceStart:    return "La tecla del primer trozo (Do3 de serie); los siguientes van en las teclas de arriba.\nLOOP Slice.";
        case SliceThru:     return "Thru: cada tecla toca desde su trozo hasta el final del sample, en vez de parar en el corte siguiente.\nLOOP Slice.";
        case SliceFade:     return "Fundido antes del final de cada trozo, para que un corte en mitad de un sonido no haga clic. "
                                   "2 ms no se oye; súbelo si oyes un clic al final de los trozos largos.\nLOOP Slice.";
        case SliceShot:     return "Trozo ONE SHOT: encendido, todas las teclas tocan un solo trozo, el elegido con las flechas, como un one shot "
                                   "propio: cada tecla a su altura, en acordes, con el ADSR y los motores A a F de ONE SHOT. Al soltar la tecla "
                                   "empieza el Release; si el trozo se acaba antes, termina con su Fundido.\nLOOP Slice; el loop no cambia.";
        case SliceShotHold: return "Trozo ONE SHOT. Apagado (Tal cual): cada trozo suena como es, con su propia forma, y termina donde termina, "
                                   "aunque mantengas la tecla; el Release dice cómo acaba si la sueltas antes. Los mandos del ADSR muestran "
                                   "esa forma, y los trozos están listos en milisegundos.\nEncendido (Sostener): el motor A lo sostiene con su "
                                   "cama mientras pulsas y tu ADSR lo remodela, como en ONE SHOT; cada trozo tarda 1-2 s en prepararse. Se "
                                   "enciende solo al mover Ataque, Decay, Sustain, Curva o Fundido; Detectado vuelve a Tal cual.";
        case SliceShotPick: return "El trozo que tocan todas las teclas con Trozo ONE SHOT, en el orden de las teclas (el de la tira del editor). Las flechas "
                                   "lo cambian de uno en uno y dan la vuelta en los extremos; las notas que ya suenan siguen con el suyo.";

        // TIMBRE
        case VelBright:     return "Brillo (fuerza → brillo): cuanto más suave tocas, más oscura suena la nota, como en un instrumento real. "
                                   "A 0, todas igual de brillantes.";
        case Bow:           return "Gesto (arco o aliento): cuanto más lento es el Ataque, más oscura empieza la nota y se abre al llegar arriba, como un arco o un soplo. "
                                   "En el motor A actúa cuando alargas el Ataque bastante más que el del sample.";
        case RelDark:       return "Apagado: los agudos se apagan antes que los graves, como en una cuerda o un piano, al soltar la tecla y mientras la nota cae.";
        case RelNoise:      return "Mecanismo: volumen del gesto de un instrumento real que acompaña a la nota (elige el tipo en el menú del título TIMBRE): "
                                   "un golpe al pulsar, otro al soltar y, con Arco y Soplo, su roce o aire mientras suena. A 0, apagado.";
        case MechType:      return "Qué gesto real acompaña a la nota. » marca el que mejor encaja con este sample.\n"
                                   "Piano: tecla, macillo, apagador y pedal (sintes y plucks). Piano real: pianos, Rhodes, Wurlitzer y clavinet.\n"
                                   "Púa / Púa guitarra / Pulsado real: púa o dedo sobre cuerda.\n"
                                   "Arco / Arco real: mordida, roce y salida del arco.\n"
                                   "Tecla: órgano o clave. Soplo / Soplo real: lengua y aire.\n"
                                   "Del sample: el propio ataque del sample, a la altura de la nota.";
        case MechAdapt:     return "Adaptar: cuánto se funde el gesto con el sample (cae en su primer pico, toma su color y resuena en la nota). "
                                   "A 0, la grabación del gesto tal cual. No actúa con Del sample.";
        case MechDown:      return "Entrada: volumen del golpe al pulsar la tecla (macillo, púa, mordida del arco, lengua, pedal al pisarlo), sobre Mecanismo. "
                                   "A -60 dB no suena.";
        case MechUp:        return "Salida: volumen del golpe al soltar la tecla (apagador, dedos parando la cuerda, arco al dejarla, pedal al soltarlo), sobre Mecanismo. "
                                   "A -60 dB no suena.";
        case MechOn:        return "Enciende o apaga Mecanismo sin tocar sus ajustes, para comparar el sample con y sin su gesto.";
        case MechPerHit:    return "Por golpe: Mecanismo da su golpe de tecla en cada golpe del loop, más fuerte en los fuertes. "
                                   "Apagado, sólo al pulsar y soltar la tecla.\nEn LOOP con Por golpe.";

        // ENVOLVENTE
        case EnvMode:       return "Remodelar: tu ADSR cambia la forma del sample y conserva su carácter; con los valores detectados suena como el original.\n"
                                   "Sintetizador: el sample se vuelve un tono continuo y plano y tu ADSR lo modela desde cero, como en un sintetizador clásico.\n"
                                   "Cambiar de modo no mueve ningún mando. Motores A, B, C y D, en ONE SHOT.";
        case EnvLock:       return "Candado cerrado: al cargar otro sample, la envolvente se queda como está. Abierto: toma los valores detectados en el sample nuevo.";
        case AmpA:          return "Ataque: tiempo hasta el máximo volumen. Empieza en el valor detectado en el sample; más largo, entrada progresiva.";
        case AmpCurve:      return "Curva: la forma del Ataque. Por debajo de 1 sube rápido al principio; por encima, arranca lento y acelera.";
        case AmpD:          return "Decay: tiempo que tarda en caer del máximo al nivel de Sustain.";
        case AmpS:          return "Sustain: el nivel que se mantiene mientras sigue pulsada la tecla. En el motor A, si es mayor que el del sample, "
                                   "Reanima completa lo que falta.";
        case AmpFade:       return "Caída sus.: cuántos dB por segundo cae el Sustain, como una nota de piano que se apaga. A 0 no cae.\n"
                                   "Con Sustain Natural.";
        case AmpR:          return "Release: tiempo que tarda la nota en apagarse al soltar la tecla. En el motor A, con la envolvente cambiada, "
                                   "nunca baja de 60 ms para que el final no golpee.";
        case VelAmp:        return "Vel → Amp: cuánto cambia el volumen con la fuerza de la nota. A 0, todas suenan igual de fuertes.";
        case VelAttack:     return "Vel → Atq (velocidad al ataque): cuanto más suave tocas, más tarda la nota en subir (hasta cuatro veces el Ataque). "
                                   "Para cuerdas y vientos que entran despacio. A 0 no cambia nada.";
        case Punch:         return "Golpe: si pones un Ataque más rápido que el del sample, crea la pegada que le falta con los agudos del propio sonido.\n"
                                   "Motor A, con un Ataque más corto que el detectado.";

        // VOZ · AFINACIÓN
        case PolyMode:      return "Poly: varias notas a la vez (hasta 32).\nMono: una sola nota.\nLegato: una sola nota, que no vuelve a atacar si la anterior sigue pulsada.";
        case Glide:         return "Tiempo que tarda el tono en deslizarse de una nota a la siguiente. Para bajos y leads, con Mono o Legato.";
        case Unison:        return "Voces: copias de cada nota sonando a la vez (de 1 a 16), para dar cuerpo y anchura. Cada voz gasta CPU.\nEn ONE SHOT.";
        case UniDetune:     return "Detune: cuánto se separan en afinación las Voces. Fino al principio, amplio al final (al 100 %, ±50 cents las exteriores).\n"
                                   "Con Voces por encima de 1.";
        case UniBlend:      return "Blend: volumen de las Voces exteriores respecto a la central.\nCon Voces por encima de 1.";
        case UniWidth:      return "Ancho: separación estéreo de las Voces.\nCon Voces por encima de 1.";

        // SALIDA
        case Volume:        return "Volumen general, después de los efectos y antes de MASTER (en SALIDA). Empieza en -6 dB para dejar sitio a acordes y efectos. "
                                   "El medidor de SALIDA muestra lo que sale de verdad, después de MASTER, en dBFS; el limitador de MASTER baja los picos hasta su Techo, sin recortar.";
        case Width:         return "Stereo Width: abre o cierra el estéreo sin tocar el centro (Mid/Side). 100 %: el sonido tal cual, sin "
                                   "ningún cambio. 0 %: mono. Más de 100 %: más ancho, hasta 150 %. La suma en mono no cambia nunca. Va antes "
                                   "de Graves mono, que deja el bajo en mono por ancho que sea. La barra de fase, bajo Mono, mide la "
                                   "correlación de la salida: verde a la derecha, seguro en mono; rojo a la izquierda, se cancela al sumar a mono.";
        case MonoBass:      return "Graves mono: por debajo de esta frecuencia el sonido sale en mono, para que los graves suenen sólidos y no se cancelen en mono. "
                                   "0 lo desactiva.";
        case MonoOut:       return "Mono: suma los dos canales en uno, después de los efectos. Para comprobar cómo suena en mono o centrar el sonido.";

        // EDICIÓN
        case EndPos:        return "Final: dónde termina el sample (la línea FINAL del editor). En el motor A, si tu envolvente pide más, Reanima sigue "
                                   "el sonido desde ahí; en B y D con Sostenido, su fuente de sostenido toma el relevo antes del Final.\n"
                                   "Motores A, B, C y D (en LOOP, FINAL es el final de la Ventana).";
        case FadeIn:        return "Fundido entrada: fundido al empezar la nota, desde el Inicio. Quita el clic de empezar en mitad de un sonido.\nMotores A, B, C y D.";
        case FadeOut:       return "Fundido salida: fundido antes del Final, para que el sample se apague suave en vez de cortarse.\nMotores A, B, C y D.";
        case LoopOn:        return "Repite la zona entre Inicio bucle y Fin bucle mientras suena la nota, como un sampler clásico. En B y D sustituye "
                                   "a la fuente de sostenido; en C, al punto de sostenido.\nMotores A, B, C y D (en LOOP manda la Ventana).";
        case LoopStart:     return "Inicio bucle: dónde empieza la zona que se repite, dentro de INICIO y FINAL. También se arrastra la línea verde de la forma de onda.\n"
                                   "Motores A, B, C y D, con Bucle On.";
        case LoopEnd:       return "Fin bucle: dónde termina la zona que se repite, dentro de INICIO y FINAL. También se arrastra la línea verde de la forma de onda.\n"
                                   "Motores A, B, C y D, con Bucle On.";
        case LoopXfade:     return "Cruce: fundido entre el final y el principio del bucle, para que el salto no se oiga. De 30 a 60 ms suele bastar. "
                                   "En LOOP, el cruce de la Ventana al volver de FINAL a INICIO (el asa verde antes de FINAL en el editor).\n"
                                   "Motor A con Bucle On (en B, C y D lo funden sus granos), y LOOP Normal con Ventana.";
        case SampleGain:    return "Ganancia: volumen del sample antes de todo lo demás.";
        case Normalize:     return "Normalizar: sube o baja el sample para que su pico llegue a 0 dB.\nCon Auto Gain apagado.";
        case SampleAuto:    return "Auto Gain: iguala el volumen que se percibe de cualquier sample, sin tocar su audio. A la derecha, la ganancia que aplica.\n"
                                   "Sample: una sola para todo el sample; un loop conserva su dinámica.\n"
                                   "Por trozo: en LOOP con Slice y en Trozo ONE SHOT, cada trozo la suya (en un loop de batería sube también los golpes flojos).\n"
                                   "Sube o baja 18 dB como mucho y nunca lleva el pico por encima de 0 dB. Mientras actúa, Normalizar no hace nada.";
        case PitchEnvAmt:   return "Pitch env.: cuántos semitonos se desplaza el tono al empezar la nota antes de volver a su sitio. "
                                   "Positivo cae como un 808 o un tom; negativo, sube.";
        case PitchEnvTime:  return "Tiempo pitch: lo que tarda el tono en volver a su sitio.\nCon Pitch env. distinto de 0.";

        // FILTRO
        case FltOn:         return "Enciende el filtro de cada voz. Apagado no gasta CPU.";
        case FltType:       return "Tipo de filtro.\n"
                                   "Lowpass deja pasar los graves; Highpass, los agudos; Bandpass y Notch, una banda sí o no.\n"
                                   "Morph pasa por todos; DJ va de grave a agudo; Comb y Vowel dan resonancias y vocales.\n"
                                   "Armónico: realza o atenúa los armónicos de la nota tocada sin perder afinación ni cuerpo; también afina ruidos.";
        case FltSlope:      return "Pendiente: lo pronunciado del corte. 12 dB suave, 24 dB marcado.";
        case FltCircuit:    return "Circuito: el carácter del filtro. Clean es limpio; OSR, MS2, SMP y PRD añaden saturación y color analógico.";
        case FltFreq:       return "Frecuencia de corte. Con Armónico, el centro de la zona que se trabaja.";
        case FltRes:        return "Resonancia: realce alrededor de la frecuencia de corte. Muy alta llega a silbar.";
        case FltDrive:      return "Drive: saturación a la entrada del filtro.\nCon un Circuito distinto de Clean.";
        case FltMorph:      return "Morph/DJ: en Morph pasa entre tipos de filtro; en DJ, de grave a agudo; en Vowel, entre vocales; en Comb cambia el signo de la resonancia.\n"
                                   "Con Armónico se llama Pares/impares: 0 % sólo los impares (hueco, de clarinete), 50 % todos, 100 % sólo los pares.";
        case FltHarmGain:   return "Realce: cuánto suben (+) o bajan (-) los armónicos de la nota dentro de la Región. La fundamental nunca baja y el volumen se mantiene.\n"
                                   "Filtro Armónico.";
        case FltHarmRegion: return "Región: anchura de la zona que se trabaja, en octavas alrededor de Frecuencia. Estrecha toca un grupo de armónicos (un formante); "
                                   "ancha, todos.\nFiltro Armónico.";
        case FltKey:        return "Keytrack: el corte sigue a la nota tocada. A 100 %, sube una octava por cada octava. Evita que las notas agudas suenen apagadas.";
        case FltEnvAmt:     return "Env 2 →: cuánto mueve ENV 2 el corte en cada nota, hacia arriba (+) o hacia abajo (-).";
        case FltFollow:     return "Follower: el propio volumen del sonido mueve el corte; los golpes lo abren (+) o lo cierran (-).";
        case FltFolAtk:     return "Fol. ataque: lo rápido que reacciona el Follower cuando el sonido sube.\nCon Follower distinto de 0.";
        case FltFolRel:     return "Fol. release: lo rápido que vuelve el Follower cuando el sonido baja.\nCon Follower distinto de 0.";
        case FltMix:        return "Dry/Wet: mezcla del sonido sin filtrar y filtrado. Por debajo del 100 % filtra en paralelo y conserva cuerpo.";

        case E2A:           return "Ataque de ENV 2, la envolvente que mueve el filtro (Env 2 →) o lo que conectes en la MATRIZ.";
        case E2D:           return "Decay de ENV 2.";
        case E2S:           return "Sustain de ENV 2.";
        case E2R:           return "Release de ENV 2.";

        case Macro1: case Macro2: case Macro3: case Macro4:
            return "Mando libre: conéctalo en la MATRIZ (o arrastra su número sobre un mando) para mover uno o varios destinos a la vez. "
                   "Se automatiza desde el DAW.";

        // EXPRESIÓN MIDI
        case AtAmount:      return "Aftertouch: cuánto responde el sonido a la presión de la tecla (también al aftertouch polifónico y al soplo, CC2): "
                                   "apretar abre el brillo, sube el volumen y añade vibrato.";
        case VibDepth:      return "Vibrato: profundidad del vibrato de la rueda de modulación (y del aftertouch). Al máximo, ±50 cents.";
        case VibRate:       return "Vel. vibrato: velocidad de ese vibrato.";
        case BendRange:     return "Bend: semitonos que mueve la rueda de pitch en su extremo.";
        case ExprCC:        return "El controlador con el que llega la expresión: CC11 (lo habitual), CC4 o CC7 para un pedal, CC1 para la rueda de modulación "
                                   "o CC2 para un controlador de soplo. La expresión baja el volumen y el brillo antes de los efectos (sus colas siguen) "
                                   "y es una fuente de la MATRIZ.\n"
                                   "Con CC1 o CC2, la rueda o el soplo pasan a ser sólo expresión (dejan el vibrato y el aftertouch); abajo del todo, no suena.\n"
                                   "Aparte, el CC74 (el timbre de MPE, que algunos teclados mandan con un mando giratorio) aclara u oscurece siempre las notas: en 64, "
                                   "como son. Vuelve solo al centro al abrir un proyecto o un preset.";

        // TONALIDAD
        case KeySource:     return "De dónde sale la tonalidad que siguen CHD, el arpegiador, el secuenciador y Ajustar a la escala.\n"
                                   "MANUAL: la que elijas. Sample: la del sample (por su nombre o por su sonido). MIDI: la de las notas que tocas. "
                                   "Audio externo: la de la pista que llega por la entrada lateral (unos 20 s de música).\n"
                                   "Una estimación de menos del 60 % de confianza no se aplica: con Fijar la pasas a MANUAL.\n"
                                   "Con SYNC DAW encendido y el dispositivo MASTER LINK en cualquier pista de Ableton Live (o REANIMA Link delante de Reanima), manda la escala de Live.";
        case KeyRoot:       return "Tónica de la tonalidad.\nCon Tonalidad de: MANUAL.";
        case KeyScale:      return "Escala de la tonalidad (43: mayor, menor, modos, menores armónica y melódica, pentatónicas, blues, bebop, "
                                   "escalas de Europa del Este, Oriente Medio y Japón, simétricas y cromática). Lo que genera el ARP · SEQ queda dentro de ella.\n"
                                   "Con Tonalidad de: MANUAL (las estimadas son mayor o menor).";
        case KeySnap:       return "Ajustar a la escala: con el ARP · SEQ apagado, las notas que tocas fuera de la escala suenan como la nota de la escala más cercana. "
                                   "Para improvisar sin notas falsas.\n"
                                   "Con CHD encendido, ajusta las teclas antes de hacer el acorde (las notas propias del acorde no se mueven).\n"
                                   "No actúa con Tonalidad de: MIDI (salvo con la tonalidad de Live, por SYNC DAW).";

        case ChordSnap:     return "Ajustar al acorde: las notas que tocas suenan como la nota más cercana del acorde que suena en Ableton Live. Improvisas y siempre encajas con la canción.\n"
                                   "Necesita SYNC DAW encendido, el dispositivo MASTER LINK con su pista de acordes elegida, y la canción en marcha.\n"
                                   "Las notas que ya suenan no cambian con el acorde: el nuevo vale para la siguiente que toques. Sin acorde en ese momento, suenan como sin este botón (o ajustadas a la escala, si lo tienes encendido).\n"
                                   "Con CHD o ARP · SEQ encendidos no actúa.";

        case LiveTuning:    return "Afinación de Live: Reanima se afina con tu proyecto de Ableton Live. Si su La es 432 Hz, todo suena a 432.\n"
                                   "Necesita SYNC DAW encendido y el dispositivo MASTER LINK en una pista MIDI. Sigue el La de la afinación (entre 392 y 494 Hz), no los intervalos de una escala microtonal.\n"
                                   "Actúa como Fino, en todas las notas, con cualquier motor y también en LOOP. El valor se guarda en el proyecto.";

        // ARP · SEQ
        case ArpChords:     return "Acordes de Live: el arpegiador o el secuenciador toca solo el acorde que suena en Ableton Live, sin mantener teclas. En Seq, la frase sale de la raíz del acorde.\n"
                                   "Necesita SYNC DAW encendido, el dispositivo MASTER LINK con su pista de acordes elegida, y la canción en marcha.\n"
                                   "Si tocas teclas, mandan las tuyas; al soltarlas vuelve el acorde de Live. Sin acorde en ese momento, o en pausa, no suena.\n"
                                   "Mientras toca el acorde de Live, Latch no actúa.";
        case ArpOn:         return "Arp/Seq: enciende el arpegiador o el secuenciador. Las teclas ya no suenan tal cual: los pasos tocan notas con ellas, a ritmo.";
        case ArpMode:       return "Arp: cada paso toca la siguiente nota del acorde que mantienes.\n"
                                   "Seq: cada paso toca la nota de su carril NOTA, en grados de la tonalidad contados desde la tecla pulsada (la tecla transporta la frase). Con CHD encendido, cada paso toca el acorde entero, movido por sus grados.";
        case ArpStyle:      return "Estilo: el orden del arpegio (arriba, abajo, arriba y abajo, abajo y arriba, como tocas, aleatorio, o el acorde entero en cada paso).\n"
                                   "Modo Arp.";
        case SeqDir:        return "Dirección: cómo recorre Seq sus carriles: adelante, atrás, de ida y vuelta (Péndulo) o al azar.\nModo Seq.";
        case ArpRate:       return "Ritmo: la duración de cada paso (1/16 = semicorchea; el punto alarga la mitad, T = tresillo).";
        case ArpOctaves:    return "Octavas: el acorde se repite en esta cantidad de octavas hacia arriba. Los pasos que pasarían de la nota más aguda del MIDI "
                                   "(la 127) quedan en silencio. El arpegio toma hasta 16 teclas a la vez.\nModo Arp.";
        case ArpSwing:      return "Swing: retrasa los pasos pares; 0 % recto, 100 % tresillo (shuffle).";
        case ArpGate:       return "Gate: alarga o acorta todas las notas a la vez, sobre el GATE de cada paso. Más de 100 % une cada nota con la siguiente.";
        case ArpLatch:      return "Latch: las notas siguen sonando al soltar las teclas, hasta que pulses otro acorde.";
        case ArpSync:       return "Tempo: DAW sigue el tempo del proyecto (y sus compases con el transporte en marcha). Propio usa BPM propio y empieza al pulsar.";
        case ArpBpm:        return "BPM propio: el tempo con Tempo en Propio.";
        case ArpDensity:    return "Densidad: cuántos pasos suenan, sin cambiar tu dibujo. En el centro, los pasos tal como están. A la izquierda se van quitando, los débiles primero, hasta dejar el más fuerte; a la derecha se añaden, los fuertes primero, hasta que suenan todos.\n"
                                   "Se puede automatizar.";

        // CHD
        case ChdOn:         return "CHD: cada tecla toca un acorde entero. Desde Do3 las teclas blancas son los grados de la tonalidad en uso (Do3 = I, Re3 = II... Do4 = I una octava más arriba); las negras no suenan. Si2 cambia los botones entre Hold y Latch. De Do2 a La#2, blancas y negras, están los once botones: Mayor, Menor, Sus2, Sus4, Dis, 6, 7, maj7, 9, 11 y 13; al pulsarlos se encienden en el panel y en el teclado de CHD. Las teclas por debajo de Do2 no suenan.\n"
                                   "Con varias teclas manda la última; al soltarla vuelve la anterior que sigue pulsada.\n"
                                   "Al cambiar de acorde, las notas que comparten siguen sonando y sólo empiezan las nuevas.";
        case ChdMode:       return "Tonalidad: el acorde del grado de la tecla en la tonalidad en uso (Re en Do mayor: Re menor). Una tecla fuera de la escala "
                                   "toca un acorde prestado de un modo de la misma tónica (Lab en Do mayor viene de Do menor).\n"
                                   "Fijo: todas las teclas tocan el tipo elegido.";
        case ChdType:       return "Tipo: Auto deja que la tonalidad decida (en Fijo, Auto es Mayor). Mayor, Menor, Sus2, Sus4 o Dis fuerzan ese acorde en cualquier tecla.";
        case Chd6:          return "6: añade la sexta (en Tonalidad, la de la escala).";
        case Chd7:          return "7: añade la séptima (en Tonalidad, la de la escala: la 7 de Sol en Do mayor es Fa; en Fijo, la menor).";
        case ChdMaj7:       return "maj7: añade la séptima mayor.";
        case Chd9:          return "9: añade la novena (en Tonalidad, la de la escala).";
        case Chd11:         return "11: añade la oncena (en Tonalidad, la de la escala).";
        case Chd13:         return "13: añade la trecena (en Tonalidad, la de la escala).";
        case ChdVoicing:    return "Voicing: cada paso hacia arriba sube una octava la nota más grave; hacia abajo baja la más aguda. Recorre las inversiones "
                                   "del acorde por el registro.";
        case ChdLead:       return "Conducción suave: de los voicings cercanos al elegido, toca el que menos mueve las notas desde el acorde anterior.";
        case ChdBass:       return "Bajo: añade una nota grave bajo el acorde: la fundamental, la quinta o la nota más grave del acorde (Inversión).";
        case ChdBassOct:    return "Octava del bajo: una o dos octavas por debajo del acorde.";
        case ChdStrum:      return "Rasgueo: las notas nuevas del acorde empiezan una tras otra, separadas este tiempo, como en una guitarra. A 0 ms, a la vez.";
        case ChdStrumDir:   return "Dirección del rasgueo: de la nota más grave a la más aguda (Arriba) o al revés (Abajo).";
        case ChdHumanize:   return "Humanizar: pequeños cambios de tiempo y de fuerza en cada nota del acorde, para que no suene a máquina.";
        case ChdOctave:     return "Octava: sube o baja el acorde entero (con su bajo) de una a tres octavas. La nota sigue siendo el mismo grado de la tonalidad; cambia al momento también el acorde que suena. El teclado de CHD lo sigue mostrando donde lo tocas, en la zona de los grados.";
        case ChdButtons:    return "Botones del teclado (Do2 a La#2): Hold, el botón actúa mientras mantienes la tecla y al soltarla vuelve lo de antes (con varios tipos pulsados manda el último). Latch, cada pulsación enciende o apaga el botón y se queda así, como un clic en el panel. Con CHD encendido, Si2 en el teclado cambia de uno a otro.";
        case ChdPerStep:    return "Acordes por paso: con el ARP · SEQ encendido, CHD va después: cada paso toca un acorde (la tecla elige la nota del paso "
                                   "y CHD la convierte en acorde).\nApagado, CHD va antes: el ARP · SEQ arpegia o secuencia el acorde de CHD.";

        // MATRIZ: Sidechain
        case ScSens:        return "Sensibilidad: sube o baja la señal lateral antes de seguirla. Con una pista floja, súbela; si la fuente se queda en 100 %, bájala.";
        case ScAttack:      return "Ataque: lo rápido que sube la fuente Sidechain cuando sube la señal lateral.";
        case ScRelease:     return "Release: lo rápido que baja la fuente Sidechain cuando baja la señal lateral.";
        case ScResponse:    return "Respuesta: qué sigue la fuente Sidechain. Nivel: el volumen de la pista lateral. Graves, Medios, Agudos: sólo esa zona "
                                   "(un bombo, una voz, unos platos). Brillo: lo brillante que es, sea cual sea su volumen.";

        // FX: routing
        case FxMainLevel:   return "Nivel de la señal que entra en la cadena MAIN.";
        case FxBus1Send:    return "Envío: cuánta señal va en paralelo al BUS 1.";
        case FxBus2Send:    return "Envío: cuánta señal va en paralelo al BUS 2.";
        case FxBus1Level:   return "Nivel de salida del BUS 1.";
        case FxBus2Level:   return "Nivel de salida del BUS 2.";
        case FxBus1ToMain:  return "→ Main: la salida del BUS 1 pasa después por la cadena MAIN en vez de ir directa a la salida.";
        case FxBus2ToMain:  return "→ Main: la salida del BUS 2 pasa después por la cadena MAIN en vez de ir directa a la salida.";

        // FX: MASTER
        case MstValveOn:    return "Enciende la válvula de MASTER (también con clic en su dibujo). Entra y sale con un fundido de 30 ms, sin clics; "
                                   "apagada, el sonido pasa limpio.";
        case MstCircuit:    return "Circuito de la válvula. Suave: cálida y discreta. Intenso: más armónicos, cuerpo y densidad con los mismos Amount y Character; "
                                   "respeta los ataques. Denso: dos etapas en serie y una vía saturada en paralelo (con Color): pegado y lleno, entre los dos.";
        case StepFxOn:      return "Enciende STEP FX: tres carriles de pasos que mueven efectos (filtros, volumen, panorama, color, modulación, repeticiones, ecos y reverb) "
                                   "sobre la suma de las voces, después de los FX y antes del MASTER.";
        case StepFxStart:   return "Desde dónde cuentan los pasos. Transporte: los compases de la canción (con el DAW parado, como Libre). "
                                   "Cada nota: vuelven al primer paso con cada nota que tocas. Libre: un reloj propio que no se reinicia.";
        case SecFilterMod:  return "Enciende o apaga MOVIMIENTO (el interruptor de su pestaña): apagado, el filtro no actúa y ENV 2, los LFO y las macros "
                                   "no modulan nada; la MATRIZ tiene su propio interruptor. Sale y entra con un fundido corto, sin clics.";
        case SecChdSeq:     return "Enciende o apaga GENERADOR (el interruptor de su pestaña): apagado, CHD y el arpegiador o secuenciador no actúan "
                                   "y las teclas suenan tal cual (sus propios botones no cambian). El teclado bajo la ventana no depende de él: "
                                   "lo abre y lo cierra el botón del teclado, junto a Deshacer.";
        case SecMatrix:     return "Enciende o apaga la MATRIZ entera: apagada, ninguna fila modula nada. Sale y entra con un fundido corto, sin clics.";
        case StepFxX:       return "El pad XY de STEP FX, de izquierda a derecha: mueve los dos destinos que elijas para X "
                                   "(la Profundidad, el Deslizar o el Swing de un carril, o la Mezcla de todo STEP FX).";
        case StepFxY:       return "El pad XY de STEP FX, de abajo arriba: mueve los dos destinos que elijas para Y "
                                   "(la Profundidad, el Deslizar o el Swing de un carril, o la Mezcla de todo STEP FX).";
        case SecFx:         return "Enciende o apaga FX (el interruptor de su pestaña: la cadena Main y los dos buses): apagado, el sonido pasa limpio al STEP FX y al MASTER. "
                                   "Cruza con un fundido corto, sin clics.";
        case MstColour:     return "Color de Denso: qué parte del sonido satura su vía paralela. Graves: el bajo engorda. Plano: todo. "
                                   "Agudos: brillo y aire arriba. Sólo actúa con el circuito Denso.";
        case MstAmount:     return "Amount: cuánta válvula (armónicos, cuerpo, picos redondeados). Hasta un tercio es sutil; al máximo se nota sin llegar a distorsión dura. "
                                   "Actúa más cuanto más alto entra el sonido. En SALIDA es la franja de color bajo «Válvula» (doble clic: 22 %).";
        case MstCharacter:  return "Character: el color de la válvula, con el mismo volumen. Transparent: limpia. Warm: cálida y redonda. "
                                   "Body: además empuja los graves, más cuerpo abajo.";
        case MstOutput:     return "Output: ganancia después de la válvula y antes del limitador. 0 dB no cambia nada.";
        case MstLimiter:    return "Limitador: Apagado, LIMITER (True Peak) o DIRECT (uno u otro, nunca los dos). LIMITER: ningún pico, tampoco "
                                   "entre muestras, pasa del Techo; mira 1,5 ms por delante y baja el volumen con suavidad. DIRECT: todo "
                                   "el MASTER rápido para tocar en vivo, la salida se retrasa cerca de 1 ms en vez de 3 ms (el limitador "
                                   "mira 0,75 ms por delante y la válvula pasa a fase mínima). El host compensa el cambio solo.";
        case MstCeiling:    return "Techo: lo más alto que sale, en dBTP (pico real). -1 dBTP evita recortes al convertir a MP3, AAC o streaming.";
        default:            return "";
    }
}

const char* lfoHelp (int part)
{
    switch (part)
    {
        case 0:  return "Velocidad del LFO, en hercios. Con Sync, la marca División.";
        case 1:  return "Sync: el LFO sigue el tempo del proyecto y su velocidad la marca División.";
        case 2:  return "División: la duración de un ciclo del LFO con Sync encendido.";
        case 3:  return "Forma de la onda. S&H: un valor al azar en cada ciclo. Deriva: un movimiento lento y aleatorio, distinto en cada nota, "
                        "como un instrumento real o un analógico (con poca cantidad hacia Tono fino, da vida sin notarse).";
        case 4:  return "Retrig: encendido, cada nota reinicia el LFO; apagado, todas siguen el mismo LFO, que no se detiene.";
        default: return "Suavidad: redondea esquinas y saltos de la forma; en Deriva, quita el temblor rápido y deja la deriva lenta. A 0 %, la forma tal cual.";
    }
}

const char* matrixHelp (int part)
{
    switch (part)
    {
        case 0:  return "Fuente: lo que mueve. LFO 1-3, Env 2, Env Amp, Velocidad, Nota, Mod Wheel, Aftertouch, Macro 1-4, Aleatorio (un valor por nota), "
                        "Sidechain (otra pista; sus ajustes, en el ⚙ junto a su ficha) o Expresión (el pedal).";
        case 1:  return "Destino: lo que se mueve. Spray, Grano y Transitorio no actúan en el motor A. Tono fino mueve la afinación ±100 cents, para derivas sutiles. "
                        "Al final de la lista: Dry/Wet y Env 2 del filtro, velocidad del LFO 3, las texturas de los motores B a F (granos, Movimiento, "
                        "Mezcla gran., Ruido, Armónicos, Tono/ruido, Estéreo), los niveles y envíos de FX, Gate, Swing y Densidad de ARP · SEQ, "
                        "y Amount y Character del MASTER (estos últimos siguen a la nota más reciente).";
        default: return "Cantidad: cuánto mueve y en qué sentido, de -100 % a +100 %. A 0 no hace nada.";
    }
}
} // namespace

namespace Help
{
juce::String forParam (int index)
{
    using namespace P;

    if (index >= FxSlotBase)
    {
        switch ((index - FxSlotBase) % fxSlotStride)
        {
            case 0:  return u8 ("El efecto de esta ranura.");
            case 1:  return u8 ("Enciende o apaga el efecto de esta ranura.");
            case 2:  return u8 ("Mix: mezcla entre el sonido sin efecto y con efecto.");
            default: return {};
        }
    }

    if (index >= Lfo1Rate && index < Macro1)
        return u8 (lfoHelp ((index - Lfo1Rate) % lfoStride));

    if (matrixRowOf (index) >= 0)
        return u8 (matrixHelp (matrixPartOf (index)));

    return u8 (controlHelp (index));
}

juce::String forFxType (int type)
{
    switch (type)
    {
        case Fx::HyperDim:   return P::u8 ("Hyper añade voces desafinadas y Dimension abre el estéreo: anchura y cuerpo.");
        case Fx::Distortion: return P::u8 ("Satura o rompe el sonido, con 16 modos. Trabaja sobremuestreada para no ensuciar los agudos.");
        case Fx::Flanger:    return P::u8 ("Barrido metálico de un retardo muy corto.");
        case Fx::Phaser:     return P::u8 ("Barrido suave de muescas en el espectro.");
        case Fx::Chorus:     return P::u8 ("Dobla el sonido con pequeñas variaciones de tono: anchura y movimiento.");
        case Fx::Delay:      return P::u8 ("Repeticiones, libres o a tempo del proyecto.");
        case Fx::Compressor: return P::u8 ("Iguala el volumen. En multibanda trabaja por separado graves, medios y agudos.");
        case Fx::Reverb:     return P::u8 ("Espacio y cola, con cinco tipos de sala.");
        case Fx::EQ:         return P::u8 ("Ecualizador de dos bandas para corregir o dar color.");
        case Fx::Filter:     return P::u8 ("El filtro de Reanima aplicado a toda la mezcla en vez de a cada voz.");
        case Fx::Bode:       return P::u8 ("Desplaza todas las frecuencias los mismos hercios: sonidos metálicos e inarmónicos.");
        case Fx::Utility:    return P::u8 ("Ganancia, pan, anchura estéreo, graves en mono e inversión de polaridad.");
        case Fx::SplitLH:    return P::u8 ("Divide en graves y agudos. Los efectos siguientes sólo procesan las bandas marcadas como Procesar.");
        case Fx::SplitLMH:   return P::u8 ("Divide en graves, medios y agudos. Los efectos siguientes sólo procesan las bandas marcadas como Procesar.");
        case Fx::SplitMS:    return P::u8 ("Divide en centro y lados. Los efectos siguientes sólo procesan lo marcado como Procesar.");
        case Fx::Impronta:   return P::u8 ("Colorea el sonido con el espectro de la pista lateral (sidechain): sus graves, medios y agudos moldean el timbre. "
                                           "Sin señal lateral pasa igual. Usa Profundidad en vez de Mix.");
        case Fx::PhaseDist:  return P::u8 ("El sonido dobla su propia fase. Auto-PM: la señal mueve su propia fase (más donde es más fuerte): brillo, mordida, "
                                           "armónicos que siguen a la nota. Retardo modulado: un retardo corto cuyo tiempo sigue a los graves filtrados: un roce más oscuro y vivo.");
        default:             return P::u8 ("Elige un efecto para esta ranura.");
    }
}

juce::String forFxParam (int type, int k)
{
    static const std::vector<std::vector<const char*>> text = []
    {
        std::vector<std::vector<const char*>> t ((size_t) Fx::NumTypes);

        t[Fx::HyperDim] = { "Velocidad del movimiento de las voces.", "Cuánto se desafinan las voces.", "Número de voces de Hyper.",
                            "Nivel de las voces de Hyper.", "Tamaño del espacio de Dimension.", "Nivel de Dimension. No cambia la suma en mono." };

        t[Fx::Distortion] = { "Tipo de distorsión: cada modo tiene su carácter.", "Cantidad de distorsión.",
                              "Desplaza la señal antes de distorsionar, para un carácter asimétrico.",
                              "Filtro antes o después de la distorsión, o apagado.", "Tipo del filtro: grave, banda o agudo.",
                              "Frecuencia del filtro.", "Resonancia del filtro." };

        t[Fx::Flanger] = { "Velocidad del barrido.", "Amplitud del barrido.", "Realimentación: más metálico y resonante; negativa cambia el color.",
                           "Desfase del barrido entre izquierda y derecha." };

        t[Fx::Phaser] = { "Velocidad del barrido.", "Amplitud del barrido.", "Frecuencia central del barrido.",
                          "Realimentación: más marcado y resonante.", "Desfase del barrido entre izquierda y derecha.",
                          "Número de etapas: más etapas, más muescas." };

        t[Fx::Chorus] = { "Velocidad de la modulación.", "Retardo de la primera voz.", "Retardo de la segunda voz.",
                          "Cuánto varía el tono de las voces.", "Realimentación de las voces.", "Quita agudos del sonido procesado." };

        t[Fx::Delay] = { "Sigue el tempo del proyecto.", "Tiempo del canal izquierdo, sin Sync.", "Tiempo del canal derecho, sin Sync ni Link.",
                         "Tiempo del canal izquierdo, con Sync.", "Tiempo del canal derecho, con Sync y sin Link.",
                         "Usa el tiempo izquierdo en los dos canales.", "Cuántas repeticiones suenan (realimentación).",
                         "Normal: cada canal repite por su lado. Ping-Pong: las repeticiones saltan de lado. Tap→Delay: añade un retardo previo.",
                         "Frecuencia central del filtro de las repeticiones.", "Ancho de ese filtro, en octavas: más ancho, más limpio." };

        t[Fx::Compressor] = { "Nivel a partir del cual empieza a comprimir.", "Cuánto reduce lo que pasa del Threshold.",
                              "Lo rápido que empieza a comprimir.", "Lo rápido que deja de comprimir.", "Sube el nivel de salida.",
                              "Comprime por separado graves, medios y agudos.", "En multibanda, cuánto sube lo que queda por debajo del Threshold." };

        t[Fx::Reverb] = { "Carácter de la sala.", "Tamaño del espacio.", "Lo que tarda en apagarse la cola.",
                          "Tiempo antes de que empiece la reverb.", "Cuánto se apagan los agudos en la cola.",
                          "Quita graves de la reverb.", "Quita agudos de la reverb.", "Anchura estéreo de la reverb." };

        t[Fx::EQ] = { "Forma de la banda grave.", "Frecuencia de la banda grave.", "Ganancia de la banda grave.", "Anchura de la banda grave.",
                      "Forma de la banda aguda.", "Frecuencia de la banda aguda.", "Ganancia de la banda aguda.", "Anchura de la banda aguda." };

        t[Fx::Filter] = { "Tipo de filtro.", "Lo pronunciado del corte.", "Carácter del filtro; Clean es limpio.", "Frecuencia de corte.",
                          "Realce alrededor del corte.", "Saturación a la entrada; no actúa en Clean.", "Pasa entre tipos, de grave a agudo o entre vocales." };

        t[Fx::Bode] = { "Cuántos hercios se desplaza el sonido, hacia arriba o hacia abajo.",
                        "Desplaza izquierda y derecha en sentidos opuestos.", "Vuelve a desplazar lo ya desplazado, como una escalera." };

        t[Fx::Utility] = { "Ganancia.", "Posición en el estéreo.", "Anchura estéreo: 0 mono, 1 igual, 2 el doble de ancho.",
                           "Por debajo de esta frecuencia el sonido queda en mono; a 0 no actúa.",
                           "Invierte la polaridad del canal izquierdo.", "Invierte la polaridad del canal derecho." };

        t[Fx::SplitLH] = { "Frecuencia que separa graves y agudos.", "Nivel de los graves.", "Nivel de los agudos.",
                           "Los efectos siguientes procesan los graves.", "Los efectos siguientes procesan los agudos." };

        t[Fx::SplitLMH] = { "Frecuencia que separa graves y medios.", "Frecuencia que separa medios y agudos.", "Nivel de los graves.",
                            "Nivel de los medios.", "Nivel de los agudos.", "Los efectos siguientes procesan los graves.",
                            "Los efectos siguientes procesan los medios.", "Los efectos siguientes procesan los agudos." };

        t[Fx::SplitMS] = { "Nivel del centro.", "Nivel de los lados.", "Los efectos siguientes procesan el centro.", "Los efectos siguientes procesan los lados." };

        t[Fx::PhaseDist] = { "Auto-PM: la señal mueve su propia fase. Retardo modulado: un retardo corto que sigue a la señal filtrada.",
                             "Cuánto se dobla la fase.",
                             "Auto-PM: qué parte del sonido mueve la fase (bajo: sólo los graves la mueven, más suave).",
                             "Auto-PM: el mismo efecto en los pasajes suaves que en los fuertes.",
                             "Auto-PM: la mitad positiva mueve más que la negativa (armónicos pares).",
                             "Retardo modulado: hasta qué frecuencia la señal mueve el retardo.",
                             "Retardo modulado: resonancia de ese filtro (un tono propio en el movimiento).",
                             "Retardo modulado: cuánto puede llegar a moverse el retardo.",
                             "Cada lado mueve también la fase del otro: más ancho." };
        t[Fx::Impronta] = { "Color: sólo el timbre sigue a la pista lateral. Vocoder: también el volumen. Invertido: suena la pista lateral con el timbre y el volumen de tus notas.",
                            "Profundidad: cuánto se marca el color de la pista lateral.", "Sube o baja la pista lateral antes de escucharla.",
                            "Lo rápido que el color sigue a la pista cuando sube.", "Lo rápido que el color vuelve cuando la pista baja.",
                            "Número de bandas: más, más detalle (voces, formantes); menos, un color más amplio.",
                            "Inclina el color hacia los graves (-) o los agudos (+).",
                            "Desplaza el color hacia arriba o hacia abajo (formantes más agudos o más graves).",
                            "Frecuencia de la banda más grave.", "Frecuencia de la banda más aguda." };

        return t;
    }();

    if (type < 0 || type >= (int) text.size() || k < 0 || k >= (int) text[(size_t) type].size())
        return {};
    return P::u8 (text[(size_t) type][(size_t) k]);
}
} // namespace Help
