// 50 more STEP FX presets (07-12-2026), after the 200, made on the ten effects taken from Logic's Step FX (Paso banda,
// Muesca, Pico, Peine, Anillo, Bitcrusher, Downsampler, Chorus, Flanger, Excitador). Each follows a real case: a sound
// heard in records and the scene it comes from. No Distorsión lane, as in the 200. add (category, name, why, pattern).

// Rhythms of the scenes, on 16 steps of 1/16
const char* dembowHits  = "...x..x....x..x.";       // the dembow's snare (the kick is on the beats)
const char* tresillo    = "x..x..x.x..x..x.";       // 3-3-2, twice: funk carioca, afro house, dancehall
const char* twoStep     = "x.........x.....";       // the 2-step kick (UK garage, drum & bass)
const char* jersey      = "x.x.x...x.x.x...";       // the jersey club bounce
const char* logDrum     = "..x..x....x.x..x";       // an amapiano log drum line

//==============================================================================
const char* bandas = "Filtros de banda y pico";
add (bandas, "Wah de funk", "El wah de las guitarras de disco (Nile Rodgers y Chic): un pico resonante que sube en cada tiempo. Para teclas, guitarras y acordes picados.",
     fx ({ { Peak, R16, cuts ({ 450, 900, 1600, 2600 }), 0.6f } }));
add (bandas, "Talkbox de G-funk", "La vocal que habla del talkbox de Roger Troutman y los leads del G-funk de Dr. Dre: un paso banda que salta entre formantes a corcheas.",
     fx ({ { BandPass, R8, cuts ({ 650, 1200, 850, 1900, 700, 1400, 1000, 2200 }), 0.7f } }));
add (bandas, "Banda ácida", "La línea de 303 del acid techno de hoy (Charlotte de Witte, Amelie Lens): una banda estrecha que dibuja la frase y acentos de volumen.",
     fx ({ { BandPass, R16, cuts ({ 400, 1200, 600, 2400, 500, 900, 3200, 700, 450, 1500, 800, 2800, 600, 1000, 2000, 650 }), 0.3f },
           { Volume, R16, gate ("x-x-xx-xx-x-xx-x") } }));
add (bandas, "Formantes a negras", "Un filtro de banda que dice «a-e-o-i» a negras, como los vocoders y filtros de vocal del filter house francés.",
     fx ({ { BandPass, R4, cuts ({ 750, 1700, 500, 2500 }), 0.35f } }));
add (bandas, "Teléfono en el cuarto tiempo", "El efecto de radio o teléfono que estrecha una voz al final de la frase, como en las intros de hip-hop de Kanye West: banda estrecha sólo en el último tiempo de cada compás.",
     fx ({ { BandPass, R4, bands ({ 0, 0, 0, 1500 }) } }));
add (bandas, "Wobble en tresillos", "El wobble de dubstep y riddim (Skrillex, Excision) en corcheas de tresillo: una banda que va y viene sobre un bajo sostenido.",
     fx ({ { BandPass, R8T, cuts ({ 280, 1800, 500 }), 0.6f } }));
add (bandas, "Reese que habla", "El bajo reese de drum & bass (Noisia, Sub Focus): un pico que se pasea por los medios y una muesca lenta que lo vacía.",
     fx ({ { Peak, R16, cuts ({ 300, 600, 1200, 800, 450, 1600, 900, 500 }), 0.5f, 0.8f }, { Notch, R4, cuts ({ 400, 900, 2000, 900 }), 0.9f } }));
add (bandas, "Barrido de muesca", "Un hueco estrecho que recorre el sonido de grave a agudo en dos compases, como el phaser lento de los pads de Jon Hopkins.",
     fx ({ { Notch, R16, wave (32, 0.55f, 0.25f), 1.0f } }));
add (bandas, "Muesca en tresillos", "Un hueco que salta en tresillos de negra, el balanceo de tres del afro house de Keinemusik sobre un pad o una percusión larga.",
     fx ({ { Notch, R8T, cuts ({ 500, 500, 1400, 1400, 3500, 3500 }), 0.5f } }));
add (bandas, "Pico de log drum", "El golpe de madera del log drum del amapiano (Kabza De Small, DJ Maphorisa): un pico grave en la síncopa del bajo.",
     fx ({ { Peak, R16, bands ({ 0, 0, 180, 0, 0, 240, 0, 0, 0, 0, 160, 0, 200, 0, 0, 260 }) } }));

//==============================================================================
const char* peines = "Peine y anillo";
add (peines, "Peine en Do menor", "Un filtro en peine que hace «cantar» cualquier sonido las notas de un acorde de Do menor, como las texturas resonantes de Amon Tobin y Arca.",
     fx ({ { Comb, R8, combs ({ 130.8f, 155.6f, 196.0f, 233.1f }) } }));
add (peines, "Peine de quintas", "Un peine que alterna Do y Sol a negras con envíos a la reverb: el zumbido afinado de los pianos y ruidos procesados de Jon Hopkins.",
     fx ({ { Comb, R4, combs ({ 130.8f, 196.0f }), 0.2f }, { ReverbSend, R4, gate (".o.-") } }));
add (peines, "Campanitas de Karplus", "Golpes metálicos afinados sobre la percusión, como los plucks de Four Tet: el peine sólo en algunas semicorcheas, muy agudo.",
     fx ({ { Comb, R16, combs ({ 523.3f, 0, 0, 784.0f, 0, 0, 1046.5f, 0, 0, 784.0f, 0, 659.3f, 0, 0, 1046.5f, 0 }) } }));
add (peines, "Peine que sube", "Una subida para antes del drop: el peine sube por semitonos durante dos compases, como los risers afinados del EDM de festival.",
     fx ({ { Comb, R16, [] { std::vector<float> v; for (int i = 0; i < 32; ++i) v.push_back (std::log (130.8f * std::pow (2.0f, (float) (i / 2) / 12.0f) / 40.0f) / std::log (100.0f)); return v; }() },
           { Volume, R32, ramp (64, 0.6f, 1.0f) } }));
add (peines, "Peine dub", "El dub techno de Basic Channel: un peine grave en Do y Sol, y ecos que se escapan en el contratiempo.",
     fx ({ { Comb, R2, combs ({ 65.4f, 98.0f }), 0.3f }, { DelaySend, R8, gate ("...-...o") } }));
add (peines, "Arpa de peine", "Un arpegio de Do mayor séptima tocado por el peine sobre un pad o un ruido, como los ambientes de Brian Eno y Tycho.",
     fx ({ { Comb, R16, combs ({ 261.6f, 329.6f, 392.0f, 493.9f, 523.3f, 493.9f, 392.0f, 329.6f }) } }));
add (peines, "Voz de robot", "La voz metálica de los robots de la ciencia ficción y del electro de Kraftwerk: modulación en anillo grave que cambia a corcheas.",
     fx ({ { Ring, R8, rings ({ 90, 140, 90, 110 }) } }));
add (peines, "Campanas de anillo", "Golpes de campana inarmónica en algunos pasos, con cola de reverb, como las texturas de Aphex Twin y el IDM.",
     fx ({ { Ring, R16, rings ({ 0, 0, 1200, 0, 0, 0, 1700, 0, 0, 900, 0, 0, 2100, 0, 0, 0 }) }, { ReverbSend, R16, gate ("..o...o..o..o...") } }));
add (peines, "Anillo industrial", "El metal del techno industrial (Surgeon, Ancient Methods): anillo en los contratiempos y una puerta seca.",
     fx ({ { Ring, R16, rings ({ 0, 0, 340, 0, 0, 0, 520, 0, 0, 0, 340, 0, 0, 0, 760, 0 }) }, { Volume, R16, gate ("xxx.xxx.xxx.xx.x") } }));
add (peines, "Aleteo metálico", "Un anillo muy grave que hace aletear el sonido como un trémolo áspero, como los pads rotos de Oneohtrix Point Never.",
     fx ({ { Ring, R4, rings ({ 35, 48, 0, 42 }), 0.5f } }));

//==============================================================================
const char* lofi = "Lo-fi y digital";
add (lofi, "Crujido de trap", "El crujido digital del rage y el trap actual (Playboi Carti, Travis Scott): menos bits en algunos golpes del compás.",
     fx ({ { Bitcrush, R16, bits ({ 0, 0, 0, 5, 0, 0, 0, 0, 0, 0, 4, 0, 0, 0, 0, 3 }) } }));
add (lofi, "Sampler de 12 bits", "El grano del sampler de 12 bits del boom bap (J Dilla, Pete Rock): menos bits y menos muestreo todo el rato, suave.",
     fx ({ { Bitcrush, R1, bits ({ 12 }) }, { Downsample, R1, downs ({ 1.7f }) } }));
add (lofi, "Consola de 8 bits", "El sonido de consola del chiptune y el hyperpop (Anamanaguchi, 100 gecs): el sonido se rompe en 6 bits y baja de muestreo a corcheas.",
     fx ({ { Bitcrush, R8, bits ({ 0, 6, 0, 5 }) }, { Downsample, R8, downs ({ 0, 8, 0, 12 }) } }));
add (lofi, "Glitch de datos", "Los errores digitales del IDM de Autechre y el glitch: la frecuencia de muestreo salta a fusas en ráfagas cortas.",
     fx ({ { Downsample, R32, downs ({ 0, 0, 0, 0, 20, 35, 50, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 12, 0, 30, 0, 45, 0, 60, 0 }) } }));
add (lofi, "Hyperpop roto", "El hyperpop de SOPHIE y A.G. Cook: un sonido brillante que se rompe en bits y salta una octava arriba.",
     fx ({ { Bitcrush, R16, bits ({ 0, 0, 0, 0, 0, 0, 4, 4, 0, 0, 0, 0, 3, 0, 3, 0 }) }, { Pitch, R16, semis ({ 0, 0, 0, 0, 0, 0, 12, 12, 0, 0, 0, 0, 0, 0, 12, 0 }) } }));
add (lofi, "Transmisión", "Una radio lejana: banda estrecha y bits que vienen y van, como las voces de interludio del R&B alternativo y el lo-fi.",
     fx ({ { BandPass, R2, cuts ({ 1300, 1800 }), 0.6f }, { Bitcrush, R16, bits ({ 9, 8, 10, 7, 9, 10, 8, 6 }), 0.5f } }));
add (lofi, "Muestreo que cae", "Una transición: en dos compases el muestreo baja hasta quedarse en ruido de aliasing, como un tema que se «pixela» antes del corte.",
     fx ({ { Downsample, R16, [] { std::vector<float> v; for (int i = 0; i < 32; ++i) v.push_back ((float) i / 31.0f); return v; }(), 0.8f } }));
add (lofi, "Casete gastado", "Una cinta gastada: chorus lento que la desafina, agudos apagados y algo de grano, como el lo-fi de Mac DeMarco y los beats de estudio.",
     fx ({ { Chorus, R1, amount ("-") }, { LowPass, R1, cuts ({ 6000 }) }, { Bitcrush, R1, bits ({ 11 }) } }));
add (lofi, "Bitcrush en contratiempo", "El stab de tech house que cruje en el contratiempo (Chris Lake, Fisher): menos bits en cada corchea débil.",
     fx ({ { Bitcrush, R8, bits ({ 0, 6 }) } }));
add (lofi, "Aliasing de jungle", "El grano de los samplers de los 90 en el jungle (Goldie, LTJ Bukem): el muestreo baja en el patrón de breakbeat.",
     fx ({ { Downsample, R16, downs ({ 4, 0, 0, 6, 0, 0, 4, 0, 0, 0, 8, 0, 0, 5, 0, 0 }) } }));

//==============================================================================
const char* modula = "Chorus, flanger y brillo";
add (modula, "Flanger de jet", "El flanger de avión del French house (Stardust, Thomas Bangalter): una pasada cada medio compás, que entra y sale.",
     fx ({ { Flanger, R2, amount ("x."), 0.4f } }));
add (modula, "Flanger en contratiempo", "El charles con flanger del tech house: el flanger sólo en las corcheas débiles.",
     fx ({ { Flanger, R8, amount (".x") } }));
add (modula, "Chorus que respira", "Un chorus que se abre y se cierra a negras, como los pads del synthwave (The Midnight, FM-84).",
     fx ({ { Chorus, R4, amount ("o-x-"), 0.8f } }));
add (modula, "Coro cada cuatro compases", "Un ensanche que llega en el último compás de cada cuatro, como el estribillo que se abre en el pop electrónico.",
     fx ({ { Chorus, R1, amount ("...x"), 0.3f }, { Exciter, R1, amount ("...o"), 0.3f } }));
add (modula, "Brillo en los tiempos", "Armónicos agudos sólo en los tiempos fuertes, como el empuje de las baterías y acordes del pop de radio (Max Martin).",
     fx ({ { Exciter, R16, amount ("x...x...x...x...") } }));
add (modula, "Brillo de shaker", "El brillo de los shakers del amapiano: excitador en las semicorcheas débiles y una puerta corta.",
     fx ({ { Exciter, R16, amount (".x.-.x.-.x.-.x.x") }, { Volume, R16, gate ("x-xxx-xxx-xxx-xx") } }));
add (modula, "Flanger de reese", "El reese de neurofunk y drum & bass (Pendulum, Netsky): flanger en los golpes del bajo y un hueco que se mueve.",
     fx ({ { Flanger, R16, amount ("x..x..x.x..x..x."), 0.2f }, { Notch, R2, cuts ({ 600, 1800 }), 0.9f } }));
add (modula, "Chorus de dream pop", "Las guitarras con chorus del dream pop de Beach House y DIIV: chorus profundo y un vaivén lento entre los lados.",
     fx ({ { Chorus, R1, amount ("x") }, { Pan, R2, pans ({ -0.5f, 0.5f }), 1.0f } }));

//==============================================================================
const char* escenas = "Urbano y club con FX";
add (escenas, "Dembow con peine", "El dembow dominicano (El Alfa, Rochy RD): la puerta de volumen en el ritmo de la caja y el peine que afina cada golpe.",
     fx ({ { Volume, R16, gate ("x.-xx.xx-.-xx.xx") }, { Comb, R16, combs ({ 0, 0, 0, 220, 0, 0, 330, 0, 0, 0, 0, 220, 0, 0, 294, 0 }) } }));
add (escenas, "Perreo filtrado", "La intro filtrada del reggaetón de Tainy y Bad Bunny: paso banda en el ritmo del dembow, que se abre en el último compás.",
     fx ({ { BandPass, R16, [&] { std::vector<float> v; for (int b = 0; b < 4; ++b) for (int i = 0; i < 16; ++i) v.push_back (b == 3 ? 1.0f : std::log ((dembowHits[i] == 'x' ? 1800.0f : 900.0f) / 20.0f) / std::log (1000.0f)); return v; }(), 0.2f } }));
add (escenas, "Tamborzão de anillo", "El tamborzão del funk carioca (DJ Marlboro, Kevin o Chris): el anillo metálico en el 3-3-2 y una puerta seca.",
     fx ({ { Ring, R16, rings ({ 180, 0, 0, 240, 0, 0, 180, 0, 320, 0, 0, 240, 0, 0, 180, 0 }) }, { Volume, R16, gate (tresillo) } }));
add (escenas, "Funk automotivo", "El funk automotivo y el mandelão de São Paulo: golpes de pocos bits y bajada de muestreo, crudos y repetitivos.",
     fx ({ { Bitcrush, R16, bits ({ 4, 0, 0, 5, 0, 0, 4, 0, 6, 0, 0, 4, 0, 0, 5, 0 }) }, { Downsample, R8, downs ({ 0, 6, 0, 10 }) } }));
add (escenas, "Garage de muesca", "El 2-step del UK garage (MJ Cole, Sammy Virji): una muesca que se balancea con swing y el sonido que se agacha con el bombo partido.",
     fx ({ { Notch, R16T, cuts ({ 700, 1600, 3200, 1600, 900, 2400 }), 0.5f }, { Volume, R16, gate ("o-xxxxxxxxo-xxxx") } }));
add (escenas, "Grime de 8 bits", "El eskibeat de Wiley y el grime de 140: notas staccato de pocos bits en un ritmo cortado.",
     fx ({ { Bitcrush, R1, bits ({ 7 }) }, { Volume, R16, gate ("x.x.x..xx.x..x.x") } }));
add (escenas, "Stutter de tech house", "El build del tech house de Fisher y Chris Lake: el último tiempo tartamudea a fusas y el flanger entra en el cuarto compás.",
     fx ({ { Volume, R32, [] { std::vector<float> v; for (int i = 0; i < 32; ++i) v.push_back (i < 24 ? 1.0f : (i % 2 == 0 ? 1.0f : 0.0f)); return v; }() },
           { Flanger, R1, amount ("...x"), 0.5f } }));
add (escenas, "Rollo de drum & bass", "El rollo de drum & bass a 174 (Sub Focus, Chase & Status): la puerta en el patrón de dos pasos y una banda que barre.",
     fx ({ { Volume, R16, gate ("x-xxx-x-xxx-xxx-") }, { BandPass, R16, wave (32, 0.6f, 0.2f), 0.9f } }));
add (escenas, "Log drum con pico", "La línea de log drum del amapiano (Kabza De Small, Uncle Waffles): un pico grave que golpea la síncopa y brillo en los shakers.",
     fx ({ { Peak, R16, [&] { std::vector<float> v; for (int i = 0; i < 16; ++i) v.push_back (logDrum[i] == 'x' ? std::log (210.0f / 20.0f) / std::log (1000.0f) : 1.0f); return v; }() },
           { Exciter, R16, amount ("....-.......-...") } }));
add (escenas, "Hard techno de anillo", "El hard techno y el schranz (Sara Landry, I Hate Models): anillo y bajada de muestreo en los contratiempos a toda velocidad.",
     fx ({ { Ring, R16, rings ({ 0, 0, 420, 0, 0, 0, 420, 0, 0, 0, 420, 0, 0, 0, 640, 0 }) }, { Downsample, R16, downs ({ 0, 0, 5, 0, 0, 0, 5, 0, 0, 0, 5, 0, 0, 0, 9, 0 }) } }));
add (escenas, "Jersey club con flanger", "El rebote del jersey club (DJ Sliink, Bandmanrill): la puerta en el ritmo del bombo y un flanger que barre cada compás.",
     fx ({ { Volume, R16, gate (jersey) }, { Flanger, R1, amount ("x"), 0.0f, 0.7f } }));
add (escenas, "Afro house de peine", "El afro house tribal de &ME y Black Coffee: un peine afinado en el 3-3-2 y una muesca que gira despacio.",
     fx ({ { Comb, R16, [&] { std::vector<float> v; const float notes[] = { 110.0f, 130.8f, 146.8f }; int n = 0; for (int i = 0; i < 16; ++i) v.push_back (tresillo[i] == 'x' ? std::log (notes[n++ % 3] / 40.0f) / std::log (100.0f) : 0.0f); return v; }() },
           { Notch, R16, wave (64, 0.6f, 0.2f), 1.0f } }));
