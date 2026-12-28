#include "TabGuides.h"

// The guides of the pages (30-11-2026 review; 16-12-2026 one per page of the Nueva: SONIDO, MOVIMIENTO, GENERADOR, FX
// and SALIDA with MASTER). Each step teaches by doing: a sentence or two on what the thing is for
// (not a repeat of its tooltip, which says what each control does), then "Pruébalo" (one action), "Resultado" (what
// you will hear or see) and, when it helps, "Para empezar" (a good first setting). Three levels per page: 1 Fundamentos,
// 2 Aplicación práctica, 3 Avanzado. The manuals (docs/manual) follow the same order; docs/manual/ayuda_integrada.md
// lists every step (docs/manual/extraer_ayuda.py).
namespace TabGuides
{
namespace
{
using Step = GuideOverlay::Step;

// What a step lights up: the whole panel (or row, or slot) its controls belong to, and inside it the
// controls themselves, outlined one by one.
struct Pick
{
    Area target;
    Focus focus;
    Pick (Area a = {}, Focus f = {}) : target (std::move (a)), focus (std::move (f)) {}
};

Area unite (std::vector<Area> areas)
{
    return [areas]
    {
        juce::Rectangle<int> r;
        for (const auto& a : areas)
        {
            const auto x = a ? a() : juce::Rectangle<int>();
            if (! x.isEmpty())
                r = r.isEmpty() ? x : r.getUnion (x);
        }
        return r;
    };
}

Focus join (std::vector<Focus> parts)
{
    return [parts]
    {
        std::vector<juce::Rectangle<int>> all;
        for (const auto& f : parts)
            if (f)
                for (const auto& r : f())
                    all.push_back (r);
        return all;
    };
}

// The first that shows, or the second.
Pick either (Pick a, Pick b)
{
    const auto ta = a.target, tb = b.target;
    const auto fa = a.focus, fb = b.focus;
    return { [ta, tb] { const auto r = ta(); return r.isEmpty() ? tb() : r; },
             [ta, fa, fb]
             {
                 const auto& f = ! ta().isEmpty() ? fa : fb;
                 return f ? f() : std::vector<juce::Rectangle<int>>();
             } };
}

Pick both (Pick a, Pick b)
{
    return { unite ({ a.target, b.target }), join ({ a.focus, b.focus }) };
}

// Writes the steps of one page. A page puts together what were two tabs (SONIDO: SAMPLE and EDICIÓN...): each part
// writes its levels, and the steps are then ordered by level (stable: each part's order is kept).
struct Writer
{
    const Targets& t;
    const int tab;
    int level = 1;
    juce::String view;                  // what the next steps open on the page (Step::view)
    std::vector<Step> steps;

    // Things by key, their panels, and the things outlined inside (not when a thing is the panel itself).
    Pick keys (std::vector<juce::String> names) const
    {
        auto rect = t.rect, group = t.group;
        Area target = [group, names]
        {
            juce::Rectangle<int> r;
            for (const auto& n : names)
            {
                const auto x = group (n);
                if (! x.isEmpty())
                    r = r.isEmpty() ? x : r.getUnion (x);
            }
            return r;
        };
        Focus focus = [rect, group, names]
        {
            std::vector<juce::Rectangle<int>> all;
            for (const auto& n : names)
            {
                const auto x = rect (n);
                if (! x.isEmpty() && x != group (n))
                    all.push_back (x);
            }
            return all;
        };
        return { target, focus };
    }
    Pick id (const juce::String& key) const { return keys ({ key }); }
    Pick param (int index) const { return id ("p:" + juce::String (index)); }
    Pick params (std::vector<int> indices) const
    {
        std::vector<juce::String> names;
        for (const int i : indices)
            names.push_back ("p:" + juce::String (i));
        return keys (names);
    }
    Pick section (const char* title) const
    {
        auto rect = t.rect;
        const auto key = "s:" + P::u8 (title);
        return { [rect, key] { return rect (key); } };
    }
    Pick button (const char* text) const { return id ("text:" + P::u8 (text)); }
    Pick buttons (std::vector<const char*> texts) const
    {
        std::vector<juce::String> names;
        for (const auto* x : texts)
            names.push_back ("text:" + P::u8 (x));
        return keys (names);
    }
    Pick area (const char* name) const { return { t.area (name) }; }

    // title, what it is for, what to light up, Pruébalo (one action), Resultado (what follows), Para empezar (optional)
    void add (const char* title, const char* text, Pick pick, const char* action, const char* expect, const char* tip = "")
    {
        Step step { P::u8 (title), P::u8 (text), std::move (pick.target), tab, level, P::u8 (action), P::u8 (tip) };
        step.focus = std::move (pick.focus);
        step.expect = P::u8 (expect);
        step.motto = std::exchange (nextMotto, {});
        step.view = view;
        steps.push_back (std::move (step));
    }
    // The line of the story for the next step (08-12-2026): the sample is a soul Reanima brings back to life.
    void motto (const char* line) { nextMotto = P::u8 (line); }
    juce::String nextMotto;
};

//==============================================================================
void samplePage (Writer& w)
{
    w.level = 1;
    w.motto ("Esto es el alma: el sonido que vas a traer de vuelta.");
    w.add ("Tu sample",
           "Todo Reanima parte de un solo sample: lo analiza (nota, envolvente, si es un loop) y lo convierte en un instrumento. "
           "Una instancia nueva trae uno de demostración para practicar.",
           w.area ("sampleCard"),
           "pulsa Cargar, o arrastra un WAV, AIFF, FLAC, MP3 u OGG sobre la forma de onda.",
           "el nombre y la nota detectada aparecen junto a Cargar, y la forma de onda se redibuja.",
           "un sonido de una sola nota, sin nada más detrás.");
    w.add ("Clip de Live",
           "Carga el clip de audio seleccionado en Ableton Live sin arrastrarlo: sólo el trozo que usa el clip y, si tiene warp, con su tempo "
           "en BPM original. El botón sale junto a la carpeta cuando el dispositivo MASTER LINK está en una pista MIDI del proyecto; no pide SYNC DAW.",
           either (w.id ("liveClip"), w.area ("sampleCard")),
           "arrastra MASTER LINK a una pista MIDI (navegador de Live: Max for Live > Max MIDI Effect), selecciona un clip de audio y pulsa Clip de Live.",
           "Reanima analiza ese trozo como un sample nuevo.",
           "recorta antes el clip en Live: lo que quede fuera no se carga.");
    w.add ("La forma de onda",
           "Muestra el sample y lo que haces con él: la línea INICIO, la curva de tu envolvente (naranja) y, mientras tocas, "
           "por dónde va cada nota.",
           w.area ("waveform"),
           "arrastra la pestaña INICIO un poco a la derecha y toca una nota.",
           "la nota empieza más tarde dentro del sample, sin su golpe inicial.",
           "deja INICIO justo antes del golpe.");
    w.motto ("El ritual: de qué forma vuelve a la vida.");
    w.add ("El motor",
           "Elige cómo se rehace el sample. Cada motor enseña sólo los mandos que usa, así que el panel MOTOR cambia al elegir otro. "
           "Sugerido es el que más se acerca a tu sample: un clic lo pone. Con Auto, cada sample nuevo ya viene con él.",
           w.area ("engineCard"),
           "toca una nota con el motor A y luego la misma con el D y con el C.",
           "A suena como el original; D conserva el golpe y estira el resto; C suena más sintético.",
           "A · Reconstrucción.");
    w.add ("La envolvente",
           "Ataque, Decay, Sustain y Release deciden cómo entra, cae, se mantiene y se apaga cada nota. "
           "Empiezan en los valores que Reanima detectó en el sample.",
           w.section ("ENVOLVENTE"),
           "sube Release y toca notas cortas.",
           "cada nota se apaga más despacio al soltar la tecla. Detectado lo devuelve todo al original.",
           "cambia un mando cada vez.");
    w.add ("Sustain: Natural o Sostenido",
           "Natural deja caer la nota como en el sample (pianos, plucks). Sostenido la mantiene mientras pulsas, como un sintetizador (pads, leads).",
           either (w.param (P::SustainType), w.section ("MOTOR")),
           "elige Sostenido y mantén una tecla.",
           "la nota sigue sonando mientras la mantienes, al nivel de Sustain.");

    w.level = 2;
    w.add ("Warp: lejos de la nota original",
           "Al tocar lejos de la nota del sample, Re-Pitch acelera y acorta como un sampler clásico; Tonos y Textura mantienen la duración.",
           either (w.param (P::WarpMode), w.section ("MOTOR")),
           "elige Tonos y toca una octava por encima de la nota del sample.",
           "la nota dura lo mismo que la original y conserva su timbre, sin efecto ardilla.",
           "Tonos para notas con tono claro; Textura para pads, acordes y ruidos.");
    w.add ("Modo ADSR: Remodelar o Sintetizador",
           "Remodelar respeta el carácter del sample y sólo cambia su forma. Sintetizador lo vuelve un tono plano que tu ADSR modela desde cero.",
           either (w.param (P::EnvMode), w.section ("ENVOLVENTE")),
           "con un sample de piano, cambia a Sintetizador y mantén una nota.",
           "la nota deja de caer y se sostiene plana, como un órgano o un sinte.",
           "Remodelar.");
    w.add ("Golpe",
           "En el motor A, un Ataque más rápido que el del sample necesita una pegada que el sample no tiene: Golpe la crea.",
           w.params ({ P::AmpA, P::Punch }),
           "con el motor A y un sample suave, baja Ataque al mínimo y sube Golpe.",
           "la nota arranca con un clic de pegada que antes no tenía.");
    w.add ("TIMBRE: tocar como un instrumento",
           "Brillo y Apagado imitan cómo responde un instrumento real a la fuerza y al soltar. Mecanismo añade el gesto grabado de uno: "
           "macillo, púa, arco, tecla o soplo.",
           w.section ("TIMBRE"),
           "sube Mecanismo al 50 % y prueba varios tipos en el menú del título TIMBRE.",
           "oyes el golpe de tecla o de púa al pulsar y al soltar; » marca el que mejor encaja con tu sample.",
           "Piano real para pianos y eléctricos; Piano para plucks y sintes.");
    w.add ("Voz y afinación",
           "Poly toca acordes; Mono y Legato, una nota con Glide. Voces y Detune engordan cada nota con copias desafinadas.",
           w.section ("VOZ · AFINACIÓN"),
           "sube Voces a 5 y Detune a 25 % y toca un acorde.",
           "el sonido se ensancha y engorda, como un pad de sintetizador.",
           "para un bajo o un lead: Mono con Glide de unos 80 ms.");
    w.add ("LOOP y Slice",
           "El botón ONE SHOT / LOOP del título MOTOR cambia entre tocar el sample como nota o como loop. "
           "En LOOP, Normal lo sigue a tempo y Slice reparte sus golpes por el teclado.",
           either (w.param (P::LoopKind), w.param (P::PlayMode)),
           "carga un loop de batería, pon LOOP y Modo loop en Slice, y toca desde Do3 hacia arriba.",
           "cada tecla toca un golpe del loop.",
           "Cortes en Rejilla 1/16 para baterías cuadradas; Transitorios para ritmos sueltos.");

    w.level = 3;
    w.add ("Motores B y D: la parte sostenida",
           "Con Sustain Sostenido, B y D pasan del sample a una parte que lo mantiene vivo: Loop, Granular o Freeze. "
           "Fundido y Mezcla deciden cómo entra; Movimiento le da el color cambiante del sample.",
           either (w.param (P::SustainMode), w.section ("MOTOR")),
           "con el motor B y Sostenido, mantén una nota y cambia entre Loop, Granular y Freeze.",
           "la cola sostenida cambia de carácter: estable, granulada o congelada.",
           "Granular con Movimiento al 50 % para cuerdas y pianos.");
    w.add ("Motor D: tono, golpe y ruido",
           "El motor D separa el sample en lo que tiene nota, lo que golpea y lo que es aire o roce, cada parte con su volumen. "
           "Con las tres a 0 dB suena el sample.",
           either (w.params ({ P::ToneGain, P::TransientGain, P::AirGain, P::HitPitch }), w.area ("engineCard")),
           "elige el motor D con un sample pulsado y baja Tono al mínimo.",
           "quedan sólo la púa o el macillo y el roce, sin la nota.",
           "Golpe en Tono original para tocar lejos de la nota del sample sin que el ataque cambie.");
    w.add ("Motor E: la nube de granos",
           "El motor E deshace el sample en granos. Posición elige de dónde salen; Densidad, Grano y Spray, cómo es la nube; "
           "Deriva, si avanza por el sample.",
           either (w.params ({ P::GrainPos, P::GrainDensity, P::GrainMs, P::Spray }), w.area ("engineCard")),
           "elige el motor E, mantén una nota y mueve Posición.",
           "la textura cambia según la parte del sample de la que salen los granos.",
           "Coherente encendido para bajos y notas limpias.");
    w.add ("Motor F: Drone Maker",
           "El motor F lee el sample muy despacio (Estirar, hasta x1000) y lo vuelve un drone. El panel DRONE MAKER lo esculpe: "
           "Armónicos, Tono/ruido, octavas y quinta, y un filtro que se dibuja.",
           either (w.section ("DRONE MAKER"), w.area ("engineCard")),
           "elige el motor F, mantén un acorde y sube -1 oct y Quinta.",
           "un drone continuo con más cuerpo abajo y una quinta encima.",
           "Estirar x8 a x50 para un drone que aún respira.");
    w.add ("Oír todo, nota o golpe",
           "Para ajustar Mecanismo de oído: escucha todo, sólo la nota o sólo el gesto. No se guarda con el proyecto.",
           w.id ("listen"),
           "púlsalo hasta que diga Oír golpe y toca una nota.",
           "oyes sólo el gesto de Mecanismo, sin la nota.",
           "vuelve a Oír todo antes de seguir.");
    w.add ("Vida en cada nota",
           "Variación hace cada repetición algo distinta; Respiración mueve despacio la nota mantenida; Vida, en el motor A, la mueve como se movía el sample; "
           "Textura mezcla granos del propio sample.",
           either (w.params ({ P::Variation, P::Breath, P::BedLife, P::GrainMix }), w.section ("MOTOR")),
           "sube Variación al 20 % y repite la misma nota.",
           "las repeticiones dejan de sonar idénticas.");
    w.add ("Color lo-fi",
           "Bits y Muestreo ensucian el sonido como un sampler antiguo.",
           w.params ({ P::Bits, P::Downsample }),
           "baja Bits a 8.",
           "aparece un grano digital áspero, sobre todo en las colas.",
           "Bits 12 y Muestreo 2x para un color de sampler clásico.");
}

//==============================================================================
void editPage (Writer& w)
{
    w.level = 1;
    w.motto ("Preparar el cuerpo: lo que sobra se queda en la tumba.");
    w.add ("El editor del sample",
           "Editar, a la izquierda de la onda, la convierte en el editor: aquí se edita el audio del sample, sin tocar nunca el archivo original. "
           "La rueda acerca y aleja; con Mayús se desplaza. Otro clic en Editar vuelve a la onda.",
           w.area ("editView"),
           "arrastra sobre el principio del sonido.",
           "queda una zona seleccionada, lista para recortar, borrar o copiar.",
           "acerca con la rueda antes de seleccionar con precisión.");
    w.add ("Cortar y pegar",
           "Las herramientas trabajan sobre la selección, como en un editor de texto, también entre samples distintos.",
           w.buttons ({ "Recortar", "Borrar", "Silencio", "Copiar", "Cortar", "Pegar" }),
           "selecciona el silencio del principio y pulsa Borrar.",
           "la nota empieza antes al tocar: ya no hay hueco.");
    w.add ("Deshacer y Rehacer",
           "Recuperan cualquier cambio: una edición, un mando, un preset, una tirada del dado, un sample cargado o un patrón.",
           w.buttons ({ "Deshacer", "Rehacer" }),
           "pulsa Deshacer.",
           "vuelve lo que borraste.",
           "edita sin miedo.");
    w.add ("Recorte y nivel",
           "Final y los fundidos recortan el sample sin editarlo (motores A a D; en LOOP, INICIO y FINAL son la Ventana); Ganancia y Normalizar ajustan su nivel antes de todo. Auto Gain iguala el volumen de cualquier sample o de cada trozo.",
           w.section ("RECORTE Y NIVEL"),
           "sube Fundido entrada a 5 ms.",
           "desaparece el clic al empezar una nota a mitad de un sonido.");

    w.level = 2;
    w.add ("Fundidos y nivel de la selección",
           "A diferencia de los mandos de RECORTE Y NIVEL, estas herramientas escriben el cambio en el audio de la selección.",
           w.buttons ({ "Fundido ↗", "Fundido ↘", "Normalizar", "Ganancia ▾" }),
           "selecciona el final del sonido y pulsa Fundido ↘.",
           "la cola se apaga suave en vez de cortarse.",
           "fundidos cortos en los cortes, largos en las colas.");
    w.add ("Bucle",
           "Repite una zona del sample mientras sostienes la nota, como un sampler clásico (motor A).",
           w.section ("BUCLE"),
           "enciende On, mantén una nota y mueve Fin bucle.",
           "la nota se mantiene repitiendo la zona entre las dos líneas verdes.",
           "una zona estable del sonido y Cruce de 30 a 60 ms.");
    w.add ("Envolvente de pitch",
           "Desplaza el tono al empezar la nota y lo devuelve a su sitio: la base de un 808 o de un tom.",
           w.section ("ENVOLVENTE DE PITCH"),
           "pon Pitch env. en +12 st y toca una nota grave.",
           "cada nota cae de tono al principio, como un bombo 808.",
           "+12 st y unos 120 ms.");
    w.add ("Orden de los trozos y exportar",
           "Con LOOP en Slice, la tira muestra qué trozo toca cada tecla. EXPORTAR \u25be lleva lo que suena, con todo el proceso: "
           "Remuestrear lo carga como sample nuevo para seguir transformándolo; arrastrado a una pista de audio, te llevas el sonido.",
           w.button ("EXPORTAR \u25be"),
           "abre EXPORTAR \u25be y elige Remuestrear.",
           "lo que sonaba pasa a ser el sample; Deshacer trae el de antes.",
           "con Mayúsculas y LOOP en Slice, arrástralo a una pista MIDI: un clip que toca los trozos en el orden de la tira.");

    w.level = 3;
    w.add ("Bucle sin costura",
           "Escribe en el audio el fundido cruzado del bucle, para que el salto no se oiga en ningún motor.",
           w.button ("Bucle sin costura"),
           "con el bucle activo, púlsalo y escucha una nota larga.",
           "el punto de repetición deja de notarse.",
           "ajusta antes Inicio bucle y Fin bucle a una zona estable.");
    w.add ("Cruces por cero",
           "Mueve los bordes de la selección al cruce por cero más cercano, para que los cortes no hagan clic.",
           w.button ("Cruces por cero"),
           "selecciona una zona y púlsalo antes de Borrar o Cortar.",
           "los bordes se desplazan un poco y el corte suena limpio.");
}

//==============================================================================
void filterPage (Writer& w)
{
    w.level = 1;
    w.motto ("Su carácter y su respiración.");
    w.add ("El filtro",
           "Cada nota pasa por su propio filtro. Quita o realza frecuencias; la curva de arriba dibuja su respuesta real.",
           w.params ({ P::FltOn, P::FltType }),
           "pulsa On y gira Frecuencia hacia la izquierda mientras tocas.",
           "el sonido se oscurece y la curva baja.",
           "Lowpass, 24 dB, Clean.");
    w.add ("Frecuencia y Resonancia",
           "Frecuencia es el punto de corte; Resonancia realza lo que queda junto a él.",
           w.params ({ P::FltFreq, P::FltRes }),
           "sube Resonancia al 60 % y barre Frecuencia.",
           "un silbido sigue al barrido, el sonido clásico de un sintetizador.",
           "Frecuencia sobre 2 kHz y Resonancia 20 %.");
    w.add ("ENV 2",
           "Una segunda envolvente para mover el filtro (con Env 2 →) o cualquier destino de la MATRIZ.",
           w.section ("ENV 2"),
           "baja el Sustain de ENV 2 y sube Env 2 → en el filtro.",
           "cada nota abre el filtro y lo vuelve a cerrar.",
           "Ataque corto, Decay de unos 300 ms y Sustain bajo.");
    w.view = "lfo1";
    w.add ("LFO",
           "Tres osciladores lentos que mueven lo que conectes. Solos no hacen nada: hay que conectarlos. Las pestañas 1 · 2 · 3 eligen cuál ves; "
           "un punto marca los que ya mueven algo.",
           w.section ("LFO 1"),
           "arrastra la ficha LFO 1 de la MATRIZ sobre el mando Frecuencia del FILTRO.",
           "los mandos que puede mover se marcan en verde; al soltar, el filtro se mueve solo y la conexión aparece en la MATRIZ.");
    w.view = {};

    w.level = 2;
    w.add ("Keytrack",
           "Hace que el corte siga a la nota, para que las agudas no suenen apagadas ni las graves chillonas.",
           w.param (P::FltKey),
           "con un Lowpass cerrado, sube Keytrack a 100 % y toca en todo el teclado.",
           "las notas agudas suenan igual de abiertas que las graves.",
           "50 %.");
    w.add ("Macros",
           "Cuatro mandos libres para controlar varias cosas con un gesto, desde Reanima o desde un controlador del DAW.",
           w.section ("MACROS"),
           "arrastra el número 1 del título MACROS sobre Frecuencia y gira Macro 1.",
           "Macro 1 abre y cierra el filtro.",
           "un macro para el brillo y otro para el espacio.");
    w.add ("Expresión MIDI",
           "Lo que tu teclado aporta además de las notas: rueda de pitch, rueda de modulación (vibrato), presión y el pedal de expresión.",
           w.section ("EXPRESIÓN MIDI"),
           "mueve la rueda de modulación mientras tocas.",
           "los medidores RUEDA y VIBRATO se mueven y la nota vibra.",
           "Bend 2 st; CC de expresión en CC11 salvo que tu pedal use otro.");
    w.add ("Drive y Morph",
           "Drive satura la entrada del filtro (con un Circuito distinto de Clean); Morph/DJ recorre tipos, de grave a agudo o vocales.",
           w.params ({ P::FltDrive, P::FltMorph }),
           "elige el tipo Vowel y mueve Morph/DJ.",
           "el sonido pasa de una vocal a otra, como si hablara.",
           "Drive de 3 a 6 dB para dar cuerpo.");

    w.level = 3;
    w.add ("Follower",
           "El propio volumen del sonido mueve el corte: los golpes lo abren y las colas lo cierran.",
           w.params ({ P::FltFollow, P::FltFolAtk, P::FltFolRel }),
           "sube Follower y toca unas notas fuertes y otras suaves.",
           "las fuertes salen más brillantes que las suaves.",
           "Fol. ataque 5 ms y Fol. release 100 ms.");
    w.add ("Armónico",
           "Un filtro que trabaja sobre los armónicos de la nota tocada: los realza o los atenúa sin perder afinación ni volumen.",
           w.param (P::FltType),
           "elige Armónico, Realce +9 dB y mueve Frecuencia mientras tocas.",
           "cambia el color de la nota como si cambiara de instrumento, sin desafinar.",
           "Keytrack 100 %; Pares/impares 0 % para un sonido hueco.");
    w.add ("Dry/Wet",
           "Mezcla el sonido filtrado con el original: por debajo del 100 % filtras en paralelo y conservas cuerpo.",
           w.param (P::FltMix),
           "con un Highpass alto, baja Dry/Wet al 50 %.",
           "vuelve el cuerpo del sonido sin perder el brillo añadido.");
    w.view = "lfo1";
    w.add ("LFO Deriva",
           "La forma Deriva es un movimiento lento y aleatorio, distinto en cada nota, como la afinación de un instrumento real o un analógico.",
           w.section ("LFO 1"),
           "pon LFO 1 en Deriva a 0,5 Hz y conéctalo en la MATRIZ a Tono fino con poca Cantidad.",
           "las notas mantenidas se mueven muy poco y suenan menos estáticas.");
    w.view = {};
}

//==============================================================================
void matrixPage (Writer& w)
{
    const int row1 = P::M1Src, row2 = P::M1Src + P::slotStride, row3 = P::slotBase (2);
    const auto rowOr = [&w] (std::vector<int> params) { return either (w.params (params), w.section ("MATRIZ")); };

    w.level = 1;
    w.motto ("Su respiración: lo que se mueve y lo que mueve.");
    w.add ("La matriz",
           "Hasta dieciséis conexiones entre algo que se mueve (Fuente) y algo que quieres mover (Destino), con su Cantidad. "
           "Enseña las que están en uso y una fila libre; arriba, todas las fuentes, para arrastrarlas sobre un mando.",
           w.section ("MATRIZ"),
           "", "", "rellena la fila libre; al usarla aparece otra.");
    w.add ("Fuente",
           "Lo que mueve: los LFO y envolventes, tu forma de tocar (Velocidad, Nota, ruedas, presión, Expresión), las macros, "
           "un valor al azar por nota u otra pista (Sidechain).",
           rowOr ({ row1 }),
           "elige LFO 1 en la fila libre.",
           "la fila queda lista; falta decir qué mueve.");
    w.add ("Destino y Cantidad",
           "El destino es el parámetro que se mueve; la Cantidad, cuánto y en qué sentido.",
           rowOr ({ row1 + 1, row1 + 2 }),
           "elige Tono y sube la Cantidad al 2 %.",
           "la nota vibra al ritmo del LFO 1: un vibrato.",
           "cantidades pequeñas: un 2 % de Tono ya es medio semitono.");

    w.level = 2;
    w.add ("Receta: wah",
           "Env 2 → Frecuencia filtro: cada nota abre el filtro y se cierra. Necesita el filtro encendido.",
           rowOr ({ row2, row2 + 1, row2 + 2 }),
           "en la fila libre: Env 2, Frecuencia filtro, Cantidad 30 %.",
           "cada nota hace «uau».",
           "filtro Lowpass con la Frecuencia baja.");
    w.add ("Receta: dinámica",
           "Velocidad → Frecuencia filtro: tocar fuerte abre el sonido.",
           rowOr ({ row3, row3 + 1, row3 + 2 }),
           "en la fila libre: Velocidad, Frecuencia filtro, Cantidad 25 %.",
           "las notas fuertes suenan más brillantes que las suaves.");
    w.add ("Clic derecho",
           "Un clic derecho en un mando enseña sus conexiones (con su cantidad y Quitar); en una fila, su cantidad y Quitar.",
           w.section ("MATRIZ"),
           "haz clic derecho en el mando Frecuencia del FILTRO.",
           "aparece la lista de lo que lo mueve.");

    w.level = 3;
    w.add ("Un macro, varios destinos",
           "La misma fuente en varias filas mueve varias cosas a la vez: un gesto, un cambio grande y controlado.",
           w.section ("MATRIZ"),
           "pon Macro 1 en dos filas: Frecuencia filtro (+) y Volumen (-).",
           "Macro 1 abre el filtro sin que el sonido suba de volumen.");
    w.view = "sidechain";
    w.add ("Sidechain",
           "Otra pista del DAW mueve el sonido. Elige la pista en el panel de entrada lateral del DAW; el ⚙ junto a la ficha Sidechain de la MATRIZ "
           "abre sus ajustes, y Respuesta decide qué escucha de ella.",
           w.section ("SIDECHAIN"),
           "pon Sidechain → Volumen con Cantidad -50 % y un bombo en la entrada lateral.",
           "el sonido baja con cada golpe de bombo (bombeo).",
           "Respuesta en Graves para seguir un bombo.");
    w.view = {};
    w.add ("Aleatorio y Expresión",
           "Aleatorio da un valor nuevo en cada nota; Expresión sigue a tu pedal (o a lo que elijas en CC de expresión).",
           rowOr ({ row1 }),
           "pon Aleatorio → Corte con Cantidad 30 %.",
           "cada nota sale con un brillo distinto.");
    w.add ("Modular la modulación",
           "Una fila puede cambiar la velocidad de los LFO 1 y 2.",
           rowOr ({ row1 + 1 }),
           "Mod Wheel → Vel. LFO 1, con LFO 1 → Tono en otra fila.",
           "el vibrato se acelera al subir la rueda.");
}

//==============================================================================
void fxPage (Writer& w)
{
    const Pick chains = both (w.section ("MAIN"), both (w.section ("BUS 1"), w.section ("BUS 2")));

    w.level = 1;
    w.motto ("Su aura: el espacio que la envuelve.");
    w.add ("Tres cadenas",
           "MAIN procesa todo el sonido, de arriba abajo. BUS 1 y BUS 2 reciben una copia en paralelo (con su Envío).",
           chains,
           "", "", "empieza poniendo efectos sólo en MAIN.");
    w.add ("Elige un efecto",
           "Cada ranura tiene un menú de efectos, un On y una barra Mix. Al pulsarla, sus mandos se abren dentro de la ranura.",
           w.id ("fxslot:0"),
           "elige Reverb en la primera ranura de MAIN.",
           "el sonido gana espacio y la ranura enseña los mandos de la reverb.");

    w.level = 2;
    w.add ("Buses en paralelo",
           "Un efecto en un bus suena junto al sonido original, no en su lugar: ideal para ecos y reverbs.",
           w.section ("BUS 1"),
           "pon un Delay en BUS 1 y sube su Envío.",
           "el eco suena detrás y el sonido sigue delante.",
           "Envío 20-30 %.");
    w.add ("Reordenar",
           "El orden cambia el sonido: una distorsión antes de la reverb no suena igual que después.",
           both (w.id ("fxslot:0"), w.id ("fxslot:1")),
           "arrastra la ranura 2 por su asa ⋮⋮ encima de la 1.",
           "los efectos cambian de orden y el sonido cambia con ellos.",
           "Distorsión → EQ → Compresor → Delay → Reverb.");
    w.add ("El dado de FX",
           "Crea una cadena nueva en MAIN y los buses, con sus ajustes, envíos y orden; a veces Libre, con hasta seis efectos. "
           "Su nivel no pasa del sonido sin efectos y Deshacer la recupera.",
           w.id ("fx-dice"),
           "pulsa el dado de FX y toca un acorde.",
           "cambian los efectos y su orden; el volumen no se dispara.");

    w.level = 3;
    w.add ("Phase Distortion",
           "Dobla la fase del propio sonido. Auto-PM: brillo y mordida que siguen a la nota. Retardo modulado: un roce más oscuro y vivo.",
           w.id ("fx-editor"),
           "pon Phase Distortion en MAIN y sube Drive mientras tocas.",
           "la nota gana armónicos sin sonar a distorsión de guitarra.",
           "Auto-PM con Drive bajo para dar vida a un pad.");
    w.add ("Splitters",
           "Dividen la señal en bandas (graves y agudos, tres bandas, o centro y lados) para que los efectos siguientes traten sólo una parte.",
           w.id ("fx-editor"),
           "pon Splitter L/H y después una Distorsión, con sólo los agudos en Procesar.",
           "los agudos se ensucian y los graves quedan limpios.");
    w.add ("Bus → Main",
           "Con → Main, la salida del bus pasa también por MAIN: un compresor en MAIN trata todo junto.",
           w.param (P::FxBus1ToMain),
           "enciéndelo con un Compresor en MAIN.",
           "el eco del bus también se comprime con el resto.");
    w.add ("Impronta",
           "Colorea el sonido con el espectro de otra pista (la entrada lateral). Sin entrada lateral, el sonido pasa igual.",
           w.id ("fx-editor"),
           "pon Impronta en MAIN y lleva una voz a la entrada lateral.",
           "tus notas toman el color de la voz.",
           "Color con Profundidad 50-70 %; Bandas 16.");
    w.add ("Sin exceso",
           "Cada efecto suma volumen y quita claridad. Apágalos de uno en uno a volumen parecido: si el sonido con efectos sólo gana por sonar más fuerte, sobra algo.",
           chains,
           "apaga un efecto con On.",
           "si no lo echas de menos, quítalo.");
}

//==============================================================================
void arpPage (Writer& w)
{
    w.level = 1;
    w.motto ("Que vuelva a hablar: acordes y frases.");
    w.add ("La tonalidad",
           "Arriba, de dónde sale la tonalidad; en DETECCIÓN, la que está en uso y lo que dicen el sample, tus notas y la entrada lateral, "
           "con lo seguras que son. CHD, el arpegiador, el secuenciador y Ajustar a la escala la siguen.",
           either (w.section ("DETECCIÓN"), w.section ("TONALIDAD")),
           "", "", "mira qué dice de tu sample.");
    w.add ("De dónde sale",
           "Puedes elegirla en MANUAL o dejar que Reanima la estime del sample, de lo que tocas o de otra pista.",
           w.param (P::KeySource),
           "elige Sample con un sample cuyo nombre diga su tonalidad (por ejemplo «_Cm»).",
           "la tonalidad en uso pasa a la del nombre del archivo.",
           "sin tonalidad en el nombre, mejor MANUAL.");
    w.add ("Acordes con una tecla",
           "Con CHD encendido, cada tecla toca un acorde de la tonalidad en uso. DETECCIÓN dice qué tocas y qué acorde genera.",
           w.param (P::ChdOn),
           "enciende CHD y toca Re con Do mayor en uso.",
           "suena Re menor (Re-Fa-La): el acorde de ese grado.",
           "sube 7 para la cuatriada.");
    w.add ("El teclado de CHD",
           "El teclado bajo la ventana (lo abre y lo cierra su botón de la cabecera) cambia con CHD encendido: Do2 a La#2 son los botones de acorde, en violeta "
           "cuando actúan; Si2 cambia Hold/Latch; desde Do3 las teclas blancas son los grados. En naranja lo que suena, con CHD, el arpegio o la "
           "secuencia (más tenue si lo sostiene el pedal), siempre en la zona de los grados aunque Octava lo suba o lo baje; con borde blanco "
           "las teclas que llegan por MIDI. Se toca también con el ratón. Con CHD apagado es un teclado de sampler normal.",
           either (w.id ("chdKeys"), w.id ("keys-panel")),
           "con el teclado abierto y CHD encendido, haz clic en Re3.",
           "se iluminan Re, Fa y La en naranja y Re3 con borde blanco: Re menor.",
           "las flechas mueven la vista una octava; se iluminan si algo suena fuera.");
    w.add ("El arpegiador",
           "Con Arp/Seq encendido, las teclas ya no suenan tal cual: los pasos tocan notas con ellas, a ritmo.",
           w.param (P::ArpOn),
           "enciende Arp/Seq y mantén Do-Mi-Sol.",
           "las tres notas suenan una tras otra, en el orden de Estilo.",
           "con Latch el acorde sigue al soltar.");
    w.add ("Los carriles",
           "Cada fila cambia algo de cada paso: si suena, su nota, octava, velocidad, duración, probabilidad y repeticiones. "
           "Clic o arrastre sobre las casillas; doble clic vuelve al valor por defecto.",
           w.section ("ARPEGIADOR · SECUENCIADOR"),
           "apaga algunos pasos en PASO.",
           "el patrón deja silencios; el recuadro naranja marca el paso que suena.");

    w.level = 2;
    w.add ("Presets y dado",
           "El menú del título trae 200 patrones por categorías (100 de arpegiador y 100 de secuenciador); las flechas los recorren y el dado "
           "crea uno nuevo. Las notas siguen tu tonalidad; Tempo, Latch y Densidad se quedan como los tengas.",
           either (w.id ("presets:arp"), w.section ("ARPEGIADOR · SECUENCIADOR")),
           "elige un preset del menú y mantén un acorde.",
           "el módulo se enciende y toca ese patrón en tu tonalidad.");
    w.add ("Ajustar a la escala",
           "Con el ARP · SEQ apagado, corrige las notas que tocas a la escala en uso.",
           w.param (P::KeySnap),
           "con Do mayor en MANUAL, enciéndelo y toca las teclas negras.",
           "suenan como las blancas más cercanas: no hay notas fuera de la escala.");
    w.add ("Ajustar al acorde",
           "Lleva las notas que tocas a las del acorde que suena en Ableton Live, por el dispositivo MASTER LINK. Con CHD o ARP · SEQ encendidos no actúa.",
           w.param (P::ChordSnap),
           "con SYNC DAW encendido y la pista de acordes elegida en MASTER LINK, enciéndelo, dale al play en Live y toca cualquier tecla.",
           "cada nota encaja con el acorde de ese momento; las que ya suenan no se mueven.");
    w.add ("Acordes de Live",
           "El arpegiador o el secuenciador toca el acorde que suena en Ableton Live, sin mantener teclas, por el dispositivo MASTER LINK. Si tocas, mandan tus teclas.",
           w.param (P::ArpChords),
           "con SYNC DAW encendido y la pista de acordes elegida en MASTER LINK, enciende ARP · SEQ y Acordes de Live, y dale al play en Live.",
           "el arpegio cambia solo con cada acorde; en pausa o sin acorde, calla.");
    w.add ("Afinación de Live",
           "Afina Reanima con el La de tu proyecto de Ableton Live (por ejemplo, 432 Hz), por el dispositivo MASTER LINK.",
           w.param (P::LiveTuning),
           "en un proyecto con otra afinación, enciende SYNC DAW y Afinación de Live, y toca una nota.",
           "suena afinada con el resto del proyecto, y la última línea de TONALIDAD dice el La en uso.");
    w.add ("Receta: la tonalidad de tu canción",
           "Con Tonalidad de en MIDI, Reanima escucha lo que tocas; cuando la estimación pasa del 60 %, se usa.",
           w.param (P::KeySource),
           "elige MIDI y toca unos compases de los acordes de tu tema.",
           "la tonalidad en uso aparece en cuanto la estimación es segura; Fijar la deja quieta.",
           "unas 16 notas bastan.");
    w.add ("Voicing y rasgueo",
           "Voicing reparte el acorde por el registro (inversiones); Conducción suave elige el que menos se mueve. Rasgueo separa las notas "
           "como una guitarra y Humanizar les quita la rigidez.",
           w.param (P::ChdVoicing),
           "con CHD encendido, gira Voicing mientras mantienes una tecla.",
           "el acorde sube o baja nota a nota sin cambiar de nombre.");
    w.add ("La escala de Live",
           "Con SYNC DAW y el dispositivo MASTER LINK en cualquier pista MIDI (o REANIMA Link delante de Reanima), la tonalidad sigue a la escala del transporte de Ableton Live.",
           either (w.id ("keySync"), w.section ("TONALIDAD")),
           "arrastra MASTER LINK a una pista MIDI (navegador de Live: Max for Live > Max MIDI Effect; pide Max for Live), enciende SYNC DAW y cambia la escala de Live.",
           "la tonalidad en uso cambia con ella y dice «la de Live».",
           "sin señal, se usa la de Tonalidad de.");
    w.add ("El acorde y la progresión",
           "Mientras mantienes tres notas o más, TOCAS dice qué acorde es y su grado en la tonalidad. PROGRESIÓN guarda los últimos ocho.",
           w.section ("DETECCIÓN"),
           "toca Do, Lam, Fa y Sol.",
           "la progresión muestra I – vi – IV – V.");
    w.add ("Receta: una frase con el secuenciador",
           "En modo Seq, el patrón es una frase en grados de la tonalidad que la tecla pulsada transporta. Con CHD, la frase la toca el acorde entero.",
           w.param (P::ArpMode),
           "pon Modo en Seq, pulsa Generar y mantén una tecla.",
           "suena una frase en la tonalidad; otra tecla la transporta.",
           "baja Densidad para frases con más silencios.");

    w.level = 3;
    w.add ("La tonalidad de otra pista",
           "Con Tonalidad de en Audio externo, Reanima estima la tonalidad de la pista que llega por la entrada lateral "
           "(en Ableton, el panel Sidechain del dispositivo). Necesita unos 20 s de música con notas.",
           w.param (P::KeySource),
           "elige Audio externo y una pista de acordes o bajo como entrada lateral; dale al Play.",
           "tras unos 20 s, la tonalidad estimada pasa a usarse.",
           "las baterías no dicen tonalidad.");
    w.add ("Carriles de distinta longitud",
           "Cada carril tiene su longitud (el menú «16 pasos»): carriles de 5 y 3 pasos tardan 15 en volver a coincidir (polirritmo). "
           "El dado de cada carril sólo cambia ese carril.",
           w.section ("ARPEGIADOR · SECUENCIADOR"),
           "pon PASO en 5 pasos.",
           "el patrón se desplaza sobre el compás y tarda más en repetirse.");
    w.add ("Llevar el patrón al DAW",
           "ARRASTRAR MIDI crea un clip con lo que tocaría el patrón; Guardar... lo guarda para otros proyectos.",
           w.button ("ARRASTRAR MIDI"),
           "arrastra ARRASTRAR MIDI a una pista MIDI.",
           "aparece un clip con la frase, desde el compás 1.");
}

void stepFxPage (Writer& w)
{
    w.level = 1;
    w.motto ("Su pulso: el ritmo al que late.");
    w.add ("STEP FX",
           "Bajo las cadenas, tres carriles de pasos que mueven efectos sobre todo lo que suena, después de FX y antes de MASTER. "
           "Al encenderlo no cambia nada: los carriles empiezan en neutro.",
           w.param (P::StepFxOn),
           "enciende STEP FX, pulsa Generar y mantén un acorde.",
           "el acorde se abre y se cierra con el filtro y se corta a ritmo con Volumen.");
    w.add ("Dibujar los pasos",
           "Arrastra sobre las casillas de un carril para dibujar; doble clic devuelve un paso a neutro. "
           "La barra sale del punto donde el efecto no hace nada: arriba para Paso bajo, Paso banda, Muesca, Pico y Volumen, abajo para los demás, "
           "el centro para Panorama, Tono y Anchura.",
           w.section ("STEP FX"),
           "con Volumen en un carril, baja a cero un paso de cada dos.",
           "el sonido se corta a semicorcheas; el recuadro naranja marca el paso que suena.");
    w.add ("Presets y dado",
           "El menú del título trae 250 presets por categorías; las flechas los recorren y el dado crea tres carriles nuevos. "
           "Inicio se queda como lo tengas.",
           either (w.id ("presets:stepfx"), w.section ("STEP FX")),
           "elige un preset del menú y toca.",
           "STEP FX se enciende con sus tres carriles.");

    w.level = 2;
    w.add ("Inicio",
           "Transporte: los pasos siguen los compases de la canción (con el DAW parado, van como Libre). "
           "Cada nota: vuelven al primer paso con cada nota. Libre: un reloj propio.",
           w.param (P::StepFxStart),
           "pon Cada nota y toca notas sueltas.",
           "cada nota empieza el patrón desde el principio.");
    w.add ("Efecto, ritmo y longitud",
           "En la cabecera de cada carril: el efecto, en grupos (filtros, con Vocal; Volumen, Panorama y Anchura; color: Distorsión, Excitador, "
           "Bitcrusher, Downsampler y Anillo; modulación: Chorus, Flanger, Phaser y Tono; tiempo: Repetidor, Reverse, Frenado, Congelar y "
           "Media vel.; envíos: Delay, Eco tiempo, Eco realim. y Reverb), "
           "el Ritmo de cada paso y cuántos pasos suenan antes de volver al primero.",
           w.section ("STEP FX"),
           "pon un carril en Delay con dos pasos arriba.",
           "en esos pasos lo que suena se manda al delay y repite; el resto queda seco.");

    w.level = 3;
    w.add ("Profundidad y Deslizar",
           "Profundidad escala lo dibujado (0: nada; al máximo, tal cual). Deslizar pasa de un paso al siguiente deslizando "
           "en vez de saltar.",
           w.section ("STEP FX"),
           "dibuja un filtro con saltos grandes y sube Deslizar.",
           "el filtro barre en vez de saltar.");
    w.add ("Swing y envolvente",
           "Swing retrasa cada segundo paso (al máximo, a tres cuartos). Ataque, Mantener y Caída dan forma al efecto dentro de cada paso: "
           "entra desde neutro, se queda y vuelve a neutro.",
           w.section ("STEP FX"),
           "con Volumen a cero en todos los pasos, sube Ataque al máximo.",
           "cada paso empieza sonando y se va apagando: una puerta que respira.");
    w.add ("Duración y Ligado",
           "Con los botones de abajo eliges qué dibujas. Duración: la parte de cada paso en la que actúa el efecto. "
           "Ligado: un clic une un paso con el siguiente; no vuelve a empezar y su valor desliza hasta el del siguiente.",
           w.section ("STEP FX"),
           "pulsa Ligado y haz clic en un paso de un filtro.",
           "ese paso barre hasta el valor del siguiente, sin salto.");
    w.add ("OPS y pad XY",
           "OPS, en cada carril: invertir, al revés, desplazar y duplicar los pasos. El pad XY mueve dos destinos por eje "
           "(Profundidad, Deslizar o Swing de un carril, o la Mezcla de todo STEP FX); se automatiza como XY: X y XY: Y.",
           w.section ("STEP FX"),
           "pon Mezcla en Y y baja el punto del pad.",
           "STEP FX se mezcla con el sonido seco hasta desaparecer.");
    w.add ("Carriles de distinta longitud",
           "Con longitudes distintas (por ejemplo 16 y 12), los carriles se desplazan entre sí y el resultado tarda más en repetirse.",
           w.section ("STEP FX"),
           "pon el filtro en 16 pasos y Volumen en 12.",
           "la combinación cambia en cada compás y vuelve a coincidir a los tres.");
}
//==============================================================================
void salidaPage (Writer& w)
{
    w.level = 1;
    w.motto ("El despertar: el último paso antes de que vuelva a la vida.");
    w.add ("SALIDA",
           "La columna de la derecha, siempre a la vista: el volumen final de Reanima con su medidor y el afinador, Stereo Width, Graves mono y Mono, con la barra de fase bajo los tres. "
           "Debajo, el resumen de MASTER y el tamaño de la ventana.",
           w.section ("SALIDA"),
           "toca fuerte y mira el medidor.",
           "el medidor marca lo que sale de verdad (pico real y LUFS); si vive pegado al Techo, baja Volumen.",
           "Volumen empieza en -6 dB: deja margen.");
    w.add ("El afinador",
           "Bajo el medidor dice qué suena en notación americana (A3, C#4) y, con varias notas, el acorde y su grado (Am7 · vi7). "
           "Su color es la afinación, con La a 440 Hz: verde afinado, amarillo un poco desviado, naranja más y rojo muy desviado.",
           either (w.id ("tuner"), w.section ("SALIDA")),
           "toca una nota y luego un acorde.",
           "el afinador dice la nota y después el acorde; con Fino en 30 ct pasa de verde a naranja.",
           "Verde: hasta 5 cents.");
    w.view = "master";
    w.add ("MASTER",
           "Lo último por lo que pasa todo: una válvula opcional, Output y un limitador que impide que nada pase del Techo. "
           "El engranaje junto a MASTER abre todos sus mandos sobre la página; el engranaje, Esc o un clic fuera lo cierran.",
           w.section ("MASTER"),
           "toca un acorde fuerte y mira el medidor REDUCCIÓN.",
           "si el sonido llega al Techo, la barra muestra cuánto lo baja el limitador.",
           "LIMITER encendido y Techo a -1 dBTP.");
    w.view = {};

    w.level = 2;
    w.view = "master";
    w.add ("La válvula",
           "Añade armónicos y cuerpo a todo el sonido. Suave es discreta; Intenso, más densa; Denso, pegado y lleno, con su Color. El halo del dibujo muestra lo que está haciendo. "
           "En SALIDA, la franja de color bajo «Válvula» es su Amount: arrástrala; doble clic, 22 %.",
           either (w.id ("master-valve"), w.section ("MASTER")),
           "haz clic en la válvula y arrastra su franja (o Amount) hasta el 60 %.",
           "el sonido gana cuerpo y calor; el filamento se calienta.",
           "Suave, Character Warm, Amount 20-40 %.");
    w.view = {};
    w.add ("Stereo Width y su barra",
           "Stereo Width abre o cierra el estéreo sin tocar el centro: 100 % es el sonido tal cual, 0 % mono, hasta 150 % más ancho. La barra "
           "de fase, bajo los tres (Width, Graves mono y Mono), mide lo que dejan: a la derecha en verde, seguro en mono; cerca del centro en ámbar, "
           "muy abierto; a la izquierda en rojo, se cancela al sumar a mono.",
           either (w.param (P::Width), w.section ("SALIDA")),
           "con Voces a 5 y Detune alto, sube Stereo Width a 140 % y mira la barra.",
           "el sonido se abre a los lados y la barra se acerca al centro; si se va a la izquierda, bájalo.",
           "100 %: el sonido tal cual. Más de 120 %, comprueba en mono.");
    w.add ("Graves mono y Mono",
           "Graves mono junta en el centro los graves por debajo de su frecuencia, para que el bajo no baile en estéreo; Mono suma todo en una sola señal.",
           w.params ({ P::MonoBass, P::MonoOut }),
           "con Voces a 5 y Detune alto, sube Graves mono a 150 Hz.",
           "los graves quedan firmes en el centro y los agudos siguen anchos.",
           "120-200 Hz para bajos y pads.");

    w.level = 3;
    w.view = "master";
    w.add ("LIMITER o DIRECT",
           "El limitador tiene dos modos que se excluyen: LIMITER (True Peak, mira 1,5 ms por delante) o DIRECT, todo el MASTER rápido "
           "para tocar en vivo (cerca de 1 ms de retardo). Pulsa el encendido otra vez para dejarlo sin limitador: con la válvula también "
           "apagada, MASTER no añade retardo.",
           either (w.param (P::MstLimiter), w.section ("MASTER")),
           "enciende DIRECT y toca: LIMITER se apaga solo.",
           "lo que tocas responde antes; el Techo se sigue respetando.",
           "LIMITER para exportar; DIRECT para tocar.");
    w.view = {};
    w.add ("El tamaño de la ventana",
           "El porcentaje de abajo cambia el tamaño, del 80 % al 200 %. También puedes arrastrar la esquina inferior derecha, o hacer doble clic en "
           "la barra de la ventana para ponerla a la altura máxima. Se recuerda para la próxima vez.",
           w.section ("SALIDA"),
           "elige 125 % en el menú del porcentaje.",
           "la ventana crece y todo se ve más grande, sin cambiar de sitio.");
}
} // namespace

Area Targets::area (const juce::String& name) const
{
    const auto found = areas.find (name);
    if (found != areas.end())
        return found->second;
    return [] { return juce::Rectangle<int>(); };
}

juce::String tabName (int page)
{
    const char* names[] { "SONIDO", "MOVIMIENTO", "GENERADOR", "FX", "SALIDA Y MASTER" };
    static_assert (std::size (names) == (size_t) numPages, "a name for each page");
    return P::u8 (names[juce::jlimit (0, numPages - 1, page)]);
}

std::vector<GuideOverlay::Step> forTab (int page, const Targets& targets)
{
    // the Nueva's page each guide shows (SALIDA and MASTER are on all of them)
    const int shown[] { 0, 1, 2, 3, -1 };
    static_assert (std::size (shown) == (size_t) numPages, "a page for each guide");
    Writer w { targets, shown[juce::jlimit (0, numPages - 1, page)] };
    switch (page)
    {
        case PageSonido:
            samplePage (w);
            w.view = "editar";
            editPage (w);
            break;
        case PageMovimiento: filterPage (w); matrixPage (w); break;
        case PageGenerador:  arpPage (w); break;
        case PageFx:         fxPage (w); stepFxPage (w); break;
        case PageSalida:     salidaPage (w); break;
        default: break;
    }
    std::stable_sort (w.steps.begin(), w.steps.end(), [] (const Step& a, const Step& b) { return a.level < b.level; });
    return std::move (w.steps);
}
} // namespace TabGuides
