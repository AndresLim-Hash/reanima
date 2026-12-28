// The 200 STEP FX presets (06-12-2026), included in makeStepFx (PatternPresets.cpp). Each follows a real case: an
// effect chain heard in records and how producers use it, and none distorts (no Distorsión lane; the sends at most
// at two thirds where they are long). add (category, name, what it follows, pattern).

// Volume shapes: a sidechain's duck and recovery over a beat
const std::vector<float> duck4 { 0.1f, 0.45f, 0.8f, 1.0f };                                      // R16: a quarter
const std::vector<float> duck8 { 0.05f, 0.3f, 0.55f, 0.75f, 0.88f, 0.95f, 1.0f, 1.0f };          // R32: a quarter
const std::vector<float> duckHard { 0.0f, 0.1f, 0.35f, 0.6f, 0.8f, 0.92f, 1.0f, 1.0f };          // R32
const std::vector<float> duckSoft { 0.55f, 0.78f, 0.92f, 1.0f };                                  // R16

//==============================================================================
const char* bombeo = "Bombeo sidechain";
add (bombeo, "Bombeo French house", "El compresor con sidechain del bombo, como en el French house de Stardust y Daft Punk: el sonido se agacha en cada negra y vuelve.",
     fx ({ { Volume, R32, duck8, 0.2f } }));
add (bombeo, "Bombeo extremo", "El bombeo exagerado de «Call on Me» de Eric Prydz: casi silencio en cada bombo y una subida larga.",
     fx ({ { Volume, R32, duckHard, 0.2f } }));
add (bombeo, "Bombeo progresivo", "Un bombeo largo y redondo, como el de deadmau5 en el progressive house: el pad respira con el bombo.",
     fx ({ { Volume, R32, { 0.25f, 0.5f, 0.7f, 0.85f, 0.95f, 1.0f, 1.0f, 1.0f }, 0.5f } }));
add (bombeo, "Bombeo big room", "Big room de festival (Swedish House Mafia, Avicii): volumen y graves se apartan juntos del bombo.",
     fx ({ { Volume, R32, { 0.02f, 0.2f, 0.5f, 0.75f, 0.9f, 1.0f, 1.0f, 1.0f }, 0.2f }, { HighPass, R32, cuts ({ 700, 400, 180, 70, 20, 20, 20, 20 }), 0.3f } }));
add (bombeo, "Bombeo discreto de pop", "El sidechain casi invisible del pop de baile actual (Dua Lipa, The Weeknd): mueve sin que se note.",
     fx ({ { Volume, R16, duckSoft, 0.3f } }));
add (bombeo, "Bombeo de bajo house", "Un bombeo en cada corchea, como el de los bajos de house que dejan sitio al bombo y al charles abierto.",
     fx ({ { Volume, R32, { 0.2f, 0.65f, 0.9f, 1.0f }, 0.2f } }));
add (bombeo, "Bombeo en tresillos", "Bombeo en negras con la subida en tresillos, como en el afro house de Black Coffee: un balanceo de tres.",
     fx ({ { Volume, R8T, { 0.2f, 0.7f, 1.0f }, 0.4f } }));
add (bombeo, "Bombeo de medio tiempo", "Una sola caída larga por medio compás, como en el future bass y el trap melódico de Flume.",
     fx ({ { Volume, R32, ramp (16, 0.05f, 1.0f), 0.5f } }));
add (bombeo, "Bombeo de garage", "El bombo partido del UK garage (Disclosure, MJ Cole): el sonido se agacha en el 1 y en el contratiempo del 3.",
     fx ({ { Volume, R16, { 0.1f, 0.5f, 0.85f, 1, 1, 1, 1, 1, 1, 1, 0.1f, 0.5f, 0.85f, 1, 1, 1 }, 0.3f } }));
add (bombeo, "Bombeo synthwave", "El pulso de los pads de synthwave (Kavinsky, The Midnight): cada negra empuja como un bombo de caja de ritmos.",
     fx ({ { Volume, R16, duck4, 0.4f } }));
add (bombeo, "Bombeo lo-fi", "Un bombeo blando con el sonido algo apagado, como en los beats lo-fi de Nujabes y la radio de estudio.",
     fx ({ { Volume, R16, { 0.65f, 0.85f, 0.95f, 1.0f }, 0.5f }, { LowPass, R4, cuts ({ 7000 }) } }));
add (bombeo, "Bombeo con filtro", "Volumen y filtro se abren juntos tras cada bombo, como en el filter house de Daft Punk y Modjo.",
     fx ({ { Volume, R16, duck4, 0.3f }, { LowPass, R16, cuts ({ 1800, 4000, 9000, 18000 }), 0.4f } }));
add (bombeo, "Bombeo de techno", "Un sidechain hondo y seco, como en el techno de Berlín: el bombo manda y el resto vive entre golpes.",
     fx ({ { Volume, R32, { 0.0f, 0.15f, 0.45f, 0.7f, 0.85f, 0.95f, 1.0f, 1.0f }, 0.15f } }));
add (bombeo, "Bombeo con swing", "Un bombeo que se recupera con swing, como en el house con groove de Kaytranada.",
     fx ({ { Volume, R16T, { 0.2f, 0.55f, 0.85f, 1.0f, 1.0f, 1.0f }, 0.3f } }));
add (bombeo, "Bombeo sólo en graves", "El sidechain multibanda del dubstep melódico y el bass music: sólo los graves se apartan del bombo, los agudos siguen.",
     fx ({ { HighPass, R32, cuts ({ 300, 220, 150, 90, 50, 20, 20, 20 }), 0.3f } }));
add (bombeo, "Bombeo a blancas", "Una respiración larga cada medio compás, como los pads de Jon Hopkins que se hinchan y se vacían.",
     fx ({ { Volume, R32, ramp (16, 0.3f, 1.0f), 0.8f } }));
add (bombeo, "Bombeo con eco", "Bombeo en negras y un eco que asoma en los contratiempos, como en el deep house de Lane 8.",
     fx ({ { Volume, R16, duck4, 0.3f }, { DelaySend, R8, gate (".o") } }));
add (bombeo, "Bombeo nu-disco", "El bombeo del nu-disco (Purple Disco Machine) con un vaivén estéreo pequeño en las corcheas.",
     fx ({ { Volume, R16, duck4, 0.3f }, { Pan, R8, pans ({ -0.2f, 0.2f }), 0.6f } }));

//==============================================================================
const char* trance = "Puertas de trance";
add (trance, "Puerta clásica de trance", "La puerta de semicorcheas que corta un pad largo, como en el trance de ATB y Paul van Dyk de finales de los 90.",
     fx ({ { Volume, R16, gate ("x.xx.xx.x.xx.xx.") } }));
add (trance, "Puerta de himno", "Una puerta amplia y abierta, como la de los pads de «Adagio for Strings» de Tiësto.",
     fx ({ { Volume, R16, gate ("xx.x.xx.xx.x.xx.") } }));
add (trance, "Puerta de Armin", "La puerta sincopada del trance de Armin van Buuren: deja huecos que hacen de percusión.",
     fx ({ { Volume, R16, gate ("x.x.xx.xx.x.xx.x") } }));
add (trance, "Puerta psytrance", "La puerta rápida del psytrance (Infected Mushroom), con el filtro que acentúa el primer golpe de cada grupo.",
     fx ({ { Volume, R16, gate ("xxx.xxx.xxx.xxx.") }, { LowPass, R16, cuts ({ 16000, 5000, 3000, 3000 }) } }));
add (trance, "Puerta uplifting", "Una puerta de dos compases que no se repite enseguida, como en el uplifting trance de Aly & Fila.",
     fx ({ { Volume, R16, gate ("x.xx.x.xx.xx.x.xx.xx.x.xx.x.x.xx") } }));
add (trance, "Puerta suave de Above & Beyond", "Una puerta que no cierra del todo, como en el trance emotivo de Above & Beyond: corta sin dejar vacío.",
     fx ({ { Volume, R16, gate ("x-ox-x-xx-ox-x-x"), 0.15f } }));
add (trance, "Puerta con acentos", "Una puerta con tres alturas de volumen, como las que se dibujan a mano en el Gross Beat de FL Studio.",
     fx ({ { Volume, R16, gate ("x.-ox.-xx.ox-.x-") } }));
add (trance, "Puerta en tresillos de trance", "La puerta en tresillos de semicorchea que da galope a los breakdowns de trance.",
     fx ({ { Volume, R16T, gate ("x.xx.x") } }));
add (trance, "Puerta hard trance", "Una puerta casi continua con cortes cortos, como en el hard trance de Scot Project.",
     fx ({ { Volume, R16, gate ("xx.xxx.xxx.xxx.x") } }));
add (trance, "Puerta y paneo", "Cada golpe de la puerta cae a un lado, como en los pads de trance progresivo de Sasha y John Digweed.",
     fx ({ { Volume, R16, gate ("x.xx.xx.x.xx.xx.") }, { Pan, R16, pans ({ -0.5f, 0.5f, -0.3f, 0.3f }) } }));
add (trance, "Puerta y eco", "Puerta de semicorcheas que suelta un eco al final de cada compás, para enlazar con el siguiente.",
     fx ({ { Volume, R16, gate ("x.xx.xx.x.xx.xx.") }, { DelaySend, R16, gate ("..............-.") } }));
add (trance, "Puerta de vocal trance", "Una puerta casi abierta para no tapar la voz, como en el vocal trance de los 2000.",
     fx ({ { Volume, R16, gate ("xx-xx-xxx-xx-x-x"), 0.1f } }));
add (trance, "Puerta de Ferry Corsten", "Una puerta con silencios largos y golpes dobles, como en el trance de Ferry Corsten.",
     fx ({ { Volume, R16, gate ("x.x.x..xx.x.x..x") } }));
add (trance, "Puerta que se abre", "La puerta corta el pad mientras el filtro sube compás a compás, como en las subidas de trance.",
     fx ({ { Volume, R16, gate ("x.xx.xx.x.xx.xx.") }, { LowPass, R1, cuts ({ 600, 1500, 4000, 18000 }), 1.0f } }));
add (trance, "Puerta goa", "La puerta del goa trance de los 90 con un paso alto que salta en los contratiempos.",
     fx ({ { Volume, R16, gate ("x.xxx.xx") }, { HighPass, R16, cuts ({ 20, 20, 300, 20 }) } }));
add (trance, "Puerta de 32 pasos", "Dos compases de puerta que van cambiando, como las que se programan para un breakdown largo.",
     fx ({ { Volume, R16, gate ("x.xx.xx.x.xx.x.xx.xx.xx.x.x.xxx.") } }));

//==============================================================================
const char* ritmo = "Ritmo y percusión";
add (ritmo, "Pulso de semicorcheas", "Corta el sonido en semicorcheas iguales: un pulso mecánico como el de las cajas de ritmos.", fx ({ { Volume, R16, gate ("x.x.x.x.x.x.x.x.") } }));
add (ritmo, "Galope", "Corchea y dos semicorcheas, el galope del rock y del italo disco.", fx ({ { Volume, R16, gate ("x.xxx.xxx.xxx.xx") } }));
add (ritmo, "Tresillo 3-3-2", "El ritmo 3-3-2 que está en el reguetón, el pop latino y el afrobeat.", fx ({ { Volume, R16, gate ("x..x..x.") } }));
add (ritmo, "Clave son", "La clave 3-2 del son cubano, la de la salsa y también la del ritmo de Bo Diddley.", fx ({ { Volume, R16, gate ("x..x..x...x.x...") } }));
add (ritmo, "Acentos de caja", "Acentos de volumen y de filtro como los de un redoble de caja: fuerte, débil, medio.",
     fx ({ { Volume, R16, { 1.0f, 0.35f, 0.6f, 0.35f, 0.9f, 0.35f, 0.6f, 0.5f } }, { LowPass, R16, cuts ({ 14000, 2500, 5000, 2500 }) } }));
add (ritmo, "Shuffle en tresillos", "El shuffle de blues y de boogie, en tresillos de semicorchea.", fx ({ { Volume, R16T, gate ("x.xx.xx.xx.-") } }));
add (ritmo, "Breakbeat", "El ritmo partido del breakbeat, con el paso alto marcando las cajas.",
     fx ({ { Volume, R16, gate ("x.x.xxx.x.x.xx.x") }, { HighPass, R16, cuts ({ 20, 20, 20, 20, 400, 20, 20, 20, 20, 20, 20, 20, 400, 20, 20, 20 }) } }));
add (ritmo, "Polirritmo 3 contra 4", "Un volumen de 3 pasos contra un filtro de 4: los dos se desplazan como en la música de Aphex Twin.",
     fx ({ { Volume, R16, gate ("x-.") }, { LowPass, R16, cuts ({ 12000, 1800, 4000, 900 }) } }));
add (ritmo, "Bossa nova", "La clave de la bossa nova de João Gilberto y Jobim, con los golpes suaves que no cierran del todo.",
     fx ({ { Volume, R16, gate ("x-ox-ox-o-x-ox-o"), 0.1f } }));
add (ritmo, "Tumbao", "El tumbao de las congas: golpes abiertos en el 4 y su anticipación, el corazón de la salsa.",
     fx ({ { Volume, R16, gate ("-.o-..x.-.o-..x.") } }));
add (ritmo, "Afrobeat", "El pulso entrecruzado del afrobeat de Fela Kuti y Tony Allen, con su paneo de guitarras a dos lados.",
     fx ({ { Volume, R16, gate ("x.xx.x.xx.x.xx.x") }, { Pan, R16, pans ({ -0.4f, 0.0f, 0.4f, 0.0f }) } }));
add (ritmo, "Dembow", "El dembow del reguetón: el bombo en cada tiempo y la caja adelantada, más suave.", fx ({ { Volume, R16, gate ("x..-..x.x..-..-.") } }));
add (ritmo, "Shuffle de Purdie", "El shuffle con notas fantasma de Bernard Purdie y Jeff Porcaro: golpes fuertes y otros apenas susurrados.",
     fx ({ { Volume, R16T, gate ("x.ox.ox.ox.o"), 0.1f } }));
add (ritmo, "Amen", "El patrón del break «Amen» que fundó el jungle y el drum and bass, con el paso alto en las cajas.",
     fx ({ { Volume, R16, gate ("x.x.x.xxx.x.xx.x") }, { HighPass, R16, cuts ({ 20, 20, 20, 20, 350, 20, 20, 350, 20, 20, 20, 20, 350, 20, 20, 20 }) } }));
add (ritmo, "Bembé 6/8", "La campana del bembé afrocubano en 12 pulsos: la base de la rumba y del jazz afrocubano.",
     fx ({ { Volume, R8T, gate ("x.x.xx.x.x.x") } }));
add (ritmo, "Ride de jazz", "El «spang-a-lang» del platillo ride del swing: negra, corchea de tresillo y negra.",
     fx ({ { Volume, R8T, gate ("x-.x-xx-.x-x"), 0.1f } }));

//==============================================================================
const char* filtros = "Filtros";
add (filtros, "Barrido lento", "Un paso bajo que se abre y se cierra en cuatro compases.", fx ({ { LowPass, R1, cuts ({ 300, 1500, 7000, 1500 }), 1.0f } }));
add (filtros, "Subida de filtro", "El paso bajo se abre poco a poco durante cuatro compases, la subida clásica del house.", fx ({ { LowPass, R4, ramp (16, cut (150), cut (18000)), 1.0f } }));
add (filtros, "Wah a corcheas", "Un wah en corcheas con el pedal a medio camino.", fx ({ { LowPass, R8, cuts ({ 450, 3200 }), 0.6f } }));
add (filtros, "Escalera de filtro", "El filtro sube y baja por escalones a semicorcheas.", fx ({ { LowPass, R16, cuts ({ 300, 600, 1200, 2400, 4800, 2400, 1200, 600 }) } }));
add (filtros, "Paso alto que respira", "Un paso alto que adelgaza y engorda el sonido cada blanca.", fx ({ { HighPass, R2, cuts ({ 20, 600, 1600, 300 }), 0.8f } }));
add (filtros, "Acid en pasos", "La línea de filtro de la TB-303 en el acid house de Phuture, sin saturar: cada paso con su corte y acentos de volumen.",
     fx ({ { LowPass, R16, cuts ({ 400, 400, 2500, 600, 400, 4000, 500, 1800, 400, 3000, 450, 600, 6000, 500, 900, 2200 }), 0.25f },
           { Volume, R16, { 1.0f, 0.75f, 0.75f, 1.0f, 0.75f, 0.75f, 1.0f, 0.75f } } }));
add (filtros, "Banda que se mueve", "Paso bajo y paso alto se mueven a la vez: una banda que recorre el sonido.",
     fx ({ { LowPass, R8, cuts ({ 1200, 2500, 5000, 9000, 5000, 2500 }), 0.7f }, { HighPass, R8, cuts ({ 150, 400, 900, 1600, 900 }), 0.7f } }));
add (filtros, "Filtro en tresillos", "El paso bajo cae en tresillos de corchea.", fx ({ { LowPass, R8T, cuts ({ 8000, 2500, 700 }), 0.3f } }));
add (filtros, "Filtro de filter house", "El filtro que abre y cierra un sample de disco durante compases, la firma del «Discovery» de Daft Punk y del French touch.",
     fx ({ { LowPass, R1, cuts ({ 400, 1200, 4000, 18000 }), 1.0f } }));
add (filtros, "Filtro de disco", "Un paso bajo que se abre del todo en la segunda mitad de cada compás, como el loop de «Lady» de Modjo.",
     fx ({ { LowPass, R2, cuts ({ 900, 18000 }), 0.8f } }));
add (filtros, "Wah de soul", "El wah de guitarra rítmica del soul de los 70 («Shaft» de Isaac Hayes): banda que sube y baja en semicorcheas.",
     fx ({ { LowPass, R16, cuts ({ 1200, 3500, 1600, 4200 }), 0.6f }, { HighPass, R16, cuts ({ 250, 700, 350, 900 }), 0.6f } }));
add (filtros, "Envelope de funk", "El filtro de envolvente del clavinet de Stevie Wonder y del bajo de Jamiroquai: se abre en el golpe y se cierra enseguida.",
     fx ({ { LowPass, R16, cuts ({ 4000, 1800, 900, 700 }), 0.5f } }));
add (filtros, "Acid largo", "Dos compases de corte de 303 que no se repiten, como en el acid techno de Hardfloor, limpio y sin saturar.",
     fx ({ { LowPass, R16, cuts ({ 500, 700, 3000, 500, 900, 600, 4500, 700, 500, 2500, 600, 800, 5000, 600, 1200, 3500,
                                   600, 500, 2000, 700, 500, 3800, 600, 900, 700, 2800, 500, 600, 6000, 700, 1500, 2500 }), 0.3f } }));
add (filtros, "Barrido de big beat", "El barrido ancho de los Chemical Brothers: el filtro sube durante dos compases y baja en los dos siguientes.",
     fx ({ { LowPass, R8, [] { auto v = ramp (16, cut (300), cut (16000)); auto d = ramp (16, cut (16000), cut (300)); v.insert (v.end(), d.begin(), d.end()); return v; }(), 1.0f } }));
add (filtros, "Filtro de Moroder", "El filtro que late en semicorcheas sobre el arpegio, como en el sonido de Giorgio Moroder.",
     fx ({ { LowPass, R16, cuts ({ 1500, 6000 }), 0.3f } }));
add (filtros, "Radio en compases pares", "El efecto de radio de los breakdowns de house: un compás lleno y el siguiente por el hilo de un teléfono.",
     fx ({ { HighPass, R1, cuts ({ 20, 500 }) }, { LowPass, R1, cuts ({ 18000, 3000 }) } }));
add (filtros, "Paso alto de breakdown", "El paso alto que vacía los graves durante dos compases para que el bombo vuelva con fuerza.",
     fx ({ { HighPass, R2, ramp (4, 0.0f, cut (900)), 1.0f } }));
add (filtros, "Filtro en tresillos de negra", "El paso bajo respira en tresillos de corchea suaves, contra el pulso de la canción.",
     fx ({ { LowPass, R8T, cuts ({ 9000, 4000, 2000, 4000, 9000, 14000 }), 1.0f } }));
add (filtros, "Filtro de dub techno", "El paso bajo lento sobre los acordes del dub techno de Basic Channel y Deepchord.",
     fx ({ { LowPass, R4, cuts ({ 900, 2500, 1300, 4000 }), 1.0f } }));
add (filtros, "Filtro de Chicago", "El filtro del house de Chicago (Frankie Knuckles) que abre los acordes en los contratiempos.",
     fx ({ { LowPass, R8, cuts ({ 2500, 9000 }), 0.4f } }));

//==============================================================================
const char* delays = "Delays y dub";
add (delays, "Eco dub de Kingston", "El lanzamiento de eco del dub de King Tubby: una sola nota al final del compás se repite y se pierde.",
     fx ({ { DelaySend, R16, gate ("............-...") } }));
add (delays, "Lanzamiento de Scientist", "Los ecos que Scientist soltaba a mano en la mesa: en el contratiempo del 2, con el sonido algo apagado.",
     fx ({ { DelaySend, R8, gate ("...-....") }, { LowPass, R4, cuts ({ 9000 }) } }));
add (delays, "Eco y cámara de Lee Perry", "El eco y la reverb de muelles del Black Ark de Lee Perry: los dos juntos en el contratiempo.",
     fx ({ { DelaySend, R8, gate (".-.....o") }, { ReverbSend, R8, gate ("...o...-") } }));
add (delays, "Eco de corchea con puntillo", "El delay de corchea con puntillo siempre abierto de The Edge en U2: cada nota rebota a tempo.",
     fx ({ { DelaySend, R4, { 0.55f } } }));
add (delays, "Delay de Gilmour", "El eco de corchea con puntillo de David Gilmour en «Run Like Hell»: más presente, la guitarra se multiplica.",
     fx ({ { DelaySend, R4, { 0.65f } }, { HighPass, R4, cuts ({ 120 }) } }));
add (delays, "Dub techno", "Ecos en los contratiempos y filtro lento: los acordes de Basic Channel y Rhythm & Sound que se disuelven.",
     fx ({ { DelaySend, R8, gate (".-.o") }, { LowPass, R2, cuts ({ 1500, 3500, 2000, 5000 }), 1.0f } }));
add (delays, "Ecos en los contratiempos", "Un eco suave en cada contratiempo, como el de los pianos del house de los 90.",
     fx ({ { DelaySend, R8, gate (".o") } }));
add (delays, "Eco al final del compás", "Los dos últimos pasos de cada compás se mandan al eco para enlazar frases.",
     fx ({ { DelaySend, R16, gate ("..............-o") } }));
add (delays, "Ecos de Burial", "Ecos dispersos y oscuros con reverb de calle mojada, como en el UK garage fantasmal de Burial.",
     fx ({ { DelaySend, R16, gate ("....o.......-...") }, { ReverbSend, R4, { 0.35f } }, { LowPass, R4, cuts ({ 6000 }) } }));
add (delays, "Ecos de Bonobo", "Un eco suave cada dos tiempos, como en el downtempo orgánico de Bonobo.",
     fx ({ { DelaySend, R4, gate (".o") } }));
add (delays, "Eco en la caja", "El eco en los tiempos 2 y 4, donde suena la caja, como en el reggae y el ska.",
     fx ({ { DelaySend, R4, gate (".-.-") } }));
add (delays, "Ecos crecientes", "El envío al eco sube durante cuatro compases hasta llenarlo todo, para terminar una sección.",
     fx ({ { DelaySend, R4, ramp (16, 0.0f, 0.65f), 1.0f } }));
add (delays, "Eco y paneo", "El sonido salta de lado a lado y su eco rebota detrás: un ping-pong doble.",
     fx ({ { Pan, R8, pans ({ -0.6f, 0.6f }) }, { DelaySend, R8, gate ("o.o.") } }));
add (delays, "Eco en tresillos", "Ecos sueltos en tresillos de corchea que se cruzan con el pulso del eco.",
     fx ({ { DelaySend, R8T, gate ("o..-.....") } }));
add (delays, "Eco de Tycho", "Un eco discreto y constante con un filtro que se mueve despacio, como en el chillwave de Tycho.",
     fx ({ { DelaySend, R4, { 0.35f } }, { LowPass, R1, cuts ({ 8000, 14000 }), 1.0f } }));
add (delays, "Eco con filtro de dub", "Ecos y un paso bajo que se abre y se cierra a blancas, como en un directo de dub.",
     fx ({ { DelaySend, R8, gate ("..-...o.") }, { LowPass, R2, cuts ({ 2000, 9000 }), 1.0f } }));
add (delays, "Eco de reggae a negras", "Un eco presente en todo, como el delay de cinta en los pianos de reggae de Studio One.",
     fx ({ { DelaySend, R4, { 0.35f } } }));
add (delays, "Eco de transición", "El último compás de cada cuatro se manda entero al eco para pasar a la siguiente parte.",
     fx ({ { DelaySend, R1, { 0.0f, 0.0f, 0.0f, 0.6f } } }));
add (delays, "Eco en el primer tiempo", "Sólo el primer golpe de cada compás va al eco, como en los efectos de directo de dub techno.",
     fx ({ { DelaySend, R16, gate ("-...............") } }));
add (delays, "Ecos de shoegaze", "Eco y reverb siempre abiertos y un paso bajo suave, como en las guitarras de Slowdive.",
     fx ({ { DelaySend, R4, { 0.3f } }, { ReverbSend, R4, { 0.35f } }, { LowPass, R4, cuts ({ 9000 }) } }));

//==============================================================================
const char* reverbs = "Reverb a ritmo";
add (reverbs, "Reverb con puerta", "La reverb cortada en seco del sonido de los 80 (Phil Collins y Hugh Padgham): la cola se para antes del siguiente golpe.",
     fx ({ { ReverbSend, R4, { 0.0f, 0.7f } }, { Volume, R16, gate ("xxx.xxx.xxx.xxx.") } }));
add (reverbs, "Reverb en las cajas", "La reverb grande sólo en los tiempos 2 y 4, como la caja de los discos de Prince y de los 80.",
     fx ({ { ReverbSend, R4, gate (".-.-") } }));
add (reverbs, "Lanzamiento de reverb", "Al final de cada cuatro compases la última frase se manda a una reverb enorme, como hace Finneas en las voces de Billie Eilish.",
     fx ({ { ReverbSend, R1, { 0.0f, 0.0f, 0.0f, 0.65f } } }));
add (reverbs, "Shoegaze", "Una pared de reverb con el filtro moviéndose despacio y un ligero vaivén, como My Bloody Valentine.",
     fx ({ { ReverbSend, R4, { 0.6f } }, { LowPass, R1, cuts ({ 5000, 9000, 6500, 12000 }), 1.0f }, { Pan, R1, pans ({ -0.2f, 0.2f }), 1.0f } }));
add (reverbs, "Catedral de Sigur Rós", "Reverb enorme que crece y decrece cada blanca y sin graves que embarren, como en Sigur Rós.",
     fx ({ { ReverbSend, R2, { 0.25f, 0.42f }, 1.0f }, { HighPass, R4, cuts ({ 110 }) } }));
add (reverbs, "Ambient de Eno", "La reverb y el filtro cambian muy despacio, como en los discos de ambient de Brian Eno.",
     fx ({ { ReverbSend, R1, wave (8, 0.45f, 0.2f), 1.0f }, { LowPass, R1, cuts ({ 4000, 7000, 11000, 7000 }), 1.0f } }));
add (reverbs, "Crecida de Jon Hopkins", "La reverb sube durante cuatro compases hasta que el sonido es todo espacio.",
     fx ({ { ReverbSend, R1, ramp (4, 0.05f, 0.65f), 1.0f } }));
add (reverbs, "Reverb en los contratiempos", "Una reverb suave en cada contratiempo: el sonido seco en el tiempo y abierto entre medias.",
     fx ({ { ReverbSend, R8, gate (".o") } }));
add (reverbs, "Hacia el primer tiempo", "La reverb crece a lo largo del compás y se corta en el 1, como una reverb al revés.",
     fx ({ { ReverbSend, R16, ramp (16, 0.0f, 0.65f) } }));
add (reverbs, "Aire de pad", "Un poco de reverb siempre y los graves limpios: el aire de los pads de los discos de Bon Iver.",
     fx ({ { ReverbSend, R4, { 0.3f } }, { HighPass, R4, cuts ({ 90 }) } }));
add (reverbs, "Reverb a corcheas con puntillo", "La reverb se abre en el ritmo 3-3-3-3-2-2 de corchea con puntillo, el de tantos riffs de pop.",
     fx ({ { ReverbSend, R16, gate ("o..o..o..o..o.o.") } }));
add (reverbs, "Reverb de balada", "La reverb crece en el tercer tiempo de cada compás, como en las baladas de piano de Adele.",
     fx ({ { ReverbSend, R4, { 0.25f, 0.25f, 0.45f, 0.35f }, 1.0f } }));
add (reverbs, "Sala que respira", "La reverb va y viene cada dos compases, como si la sala se acercara y se alejara.",
     fx ({ { ReverbSend, R2, wave (8, 0.35f, 0.25f), 1.0f } }));
add (reverbs, "Reverb y eco de dub", "Eco en el 2 y reverb en el 4, como el King Tubby que alternaba muelles y cinta.",
     fx ({ { DelaySend, R4, gate (".o..") }, { ReverbSend, R4, gate ("...-") } }));

//==============================================================================
const char* tremolo = "Trémolo y vibración";
add (tremolo, "Trémolo de surf", "El trémolo de amplificador Fender del surf y del rock de los 60: una ondulación rápida y redonda.",
     fx ({ { Volume, R16, { 1.0f, 0.35f }, 0.7f } }));
add (tremolo, "Trémolo de western", "El trémolo lento de las guitarras de los westerns de Morricone y de «Wicked Game» de Chris Isaak.",
     fx ({ { Volume, R16T, { 1.0f, 0.4f }, 0.8f } }));
add (tremolo, "Trémolo de Rhodes", "El trémolo estéreo del piano Rhodes Suitcase, como en Herbie Hancock: el sonido va de un lado a otro.",
     fx ({ { Pan, R16, pans ({ -0.6f, 0.6f }), 1.0f } }));
add (tremolo, "Trémolo cuadrado", "Un trémolo que corta más, como el de «Boulevard of Broken Dreams» de Green Day y el de «How Soon Is Now?» de The Smiths.",
     fx ({ { Volume, R16, { 1.0f, 0.2f }, 0.3f } }));
add (tremolo, "Trémolo lento", "Una ondulación tranquila en corcheas, como el trémolo de los pianos eléctricos de los 70.",
     fx ({ { Volume, R8, { 1.0f, 0.5f }, 1.0f } }));
add (tremolo, "Helicóptero", "Un trémolo muy rápido y profundo que hace vibrar el sonido como unas aspas.",
     fx ({ { Volume, R32, { 1.0f, 0.1f }, 0.4f } }));
add (tremolo, "Trémolo de gospel", "El trémolo en tresillos de las guitarras de Pops Staples y del gospel del sur.",
     fx ({ { Volume, R8T, { 1.0f, 0.55f }, 0.7f } }));
add (tremolo, "Leslie", "El giro del altavoz Leslie de un órgano Hammond: volumen y posición se mueven a la vez.",
     fx ({ { Pan, R32, pans ({ -0.3f, 0.3f }), 1.0f }, { Volume, R32, { 1.0f, 0.85f }, 1.0f } }));
add (tremolo, "Trémolo que crece", "El trémolo empieza suave y se hace profundo a lo largo del compás.",
     fx ({ { Volume, R16, { 1.0f, 0.92f, 1.0f, 0.8f, 1.0f, 0.68f, 1.0f, 0.56f, 1.0f, 0.44f, 1.0f, 0.32f, 1.0f, 0.2f, 1.0f, 0.1f }, 0.6f } }));
add (tremolo, "Motor de vibráfono", "El motor del vibráfono de Milt Jackson y Lionel Hampton: una ondulación suave en tresillos.",
     fx ({ { Volume, R16T, { 1.0f, 0.6f }, 1.0f } }));
add (tremolo, "Trémolo suave en corcheas", "Un trémolo discreto que da vida a un acorde sostenido.",
     fx ({ { Volume, R8, { 1.0f, 0.6f }, 1.0f } }));
add (tremolo, "Pulso de chillwave", "El vaivén de volumen con el sonido apagado del chillwave de Washed Out y Toro y Moi.",
     fx ({ { Volume, R8, { 1.0f, 0.55f }, 0.8f }, { LowPass, R4, cuts ({ 6000 }) } }));

//==============================================================================
const char* estereo = "Movimiento estéreo";
add (estereo, "Ping-pong a corcheas", "El sonido salta de un lado al otro en cada corchea.", fx ({ { Pan, R8, pans ({ -0.85f, 0.85f }) } }));
add (estereo, "Paneo circular", "El sonido gira despacio de un lado a otro.", fx ({ { Pan, R2, wave (8, 0.5f, 0.45f), 1.0f } }));
add (estereo, "Paneo disperso", "Cada semicorchea en un sitio distinto del estéreo.", fx ({ { Pan, R16, pans ({ -0.7f, 0.3f, 0.9f, -0.2f, 0.6f, -0.9f, 0.1f, 0.7f, -0.5f, 0.8f, -0.3f, 0.0f }) } }));
add (estereo, "Eco que rebota", "Paneo en semicorcheas y un eco que salta al otro lado.", fx ({ { Pan, R16, pans ({ -0.6f, 0.6f }) }, { DelaySend, R16, gate ("....-.......x...") } }));
add (estereo, "Ancho que respira", "El sonido se abre y se cierra con la reverb a negras.", fx ({ { Pan, R4, pans ({ -0.4f, 0.4f }), 1.0f }, { ReverbSend, R4, gate ("o.-.") , 1.0f } }));
add (estereo, "Izquierda, centro, derecha", "Tres posiciones en tresillos de corchea.", fx ({ { Pan, R8T, pans ({ -0.9f, 0.0f, 0.9f }) } }));
add (estereo, "Paneo psicodélico de los 60", "El paneo lento de lado a lado de los discos de los Beatles y de Jimi Hendrix.",
     fx ({ { Pan, R1, pans ({ -0.9f, 0.9f }), 1.0f } }));
add (estereo, "Paneo de Kraftwerk", "Saltos secos de posición, como los sonidos de máquina de Kraftwerk que cambian de altavoz.",
     fx ({ { Pan, R8, pans ({ -1.0f, 1.0f, -0.5f, 0.5f }) } }));
add (estereo, "Paneo de Tame Impala", "Un paneo ondulante con el filtro algo cerrado, como en la psicodelia de Tame Impala.",
     fx ({ { Pan, R4, wave (16, 0.5f, 0.4f), 1.0f }, { LowPass, R4, cuts ({ 8000 }) } }));
add (estereo, "Paneo al azar rápido", "Cada fusa salta a un sitio distinto, como los detalles de las producciones de Aphex Twin.",
     fx ({ { Pan, R32, pans ({ -0.6f, 0.4f, -0.1f, 0.8f, -0.8f, 0.2f, 0.6f, -0.4f, 0.1f, -0.7f, 0.5f, 0.0f, 0.7f }) } }));
add (estereo, "Pasos de lado a lado", "El sonido camina de izquierda a derecha y vuelve por escalones.",
     fx ({ { Pan, R16, pans ({ -0.8f, -0.4f, 0.0f, 0.4f, 0.8f, 0.4f, 0.0f, -0.4f }), 0.5f } }));
add (estereo, "Paneo en tresillos", "Un barrido de lado a lado en tresillos de corchea, contra el pulso.",
     fx ({ { Pan, R8T, pans ({ -0.7f, 0.0f, 0.7f, 0.0f }), 0.6f } }));
add (estereo, "Auto-pan lento", "El auto-pan suave de los pianos eléctricos en el soul y el jazz-funk de los 70.",
     fx ({ { Pan, R2, pans ({ -0.5f, 0.5f }), 1.0f } }));
add (estereo, "Ping-pong de semicorcheas", "Un ping-pong rápido que ensancha arpegios y secuencias.",
     fx ({ { Pan, R16, pans ({ -0.7f, 0.7f }) } }));
add (estereo, "Péndulo con eco", "El sonido se balancea a negras y deja ecos suaves a su paso.",
     fx ({ { Pan, R4, pans ({ -0.6f, 0.6f }), 0.8f }, { DelaySend, R4, { 0.3f } } }));
add (estereo, "Golpes a los lados", "Los tiempos 2 y 4 se abren uno a cada lado, como unas palmas dobladas en la mezcla.",
     fx ({ { Pan, R4, pans ({ 0.0f, -0.6f, 0.0f, 0.6f }) } }));

//==============================================================================
const char* puerta = "Puerta y stutter";
add (puerta, "Puerta trance", "La puerta clásica de semicorcheas para cortar un pad.", fx ({ { Volume, R16, gate ("x.xxx.x.x.xxx.x.") } }));
add (puerta, "Stutter a fusas", "Repeticiones en fusas que se cortan y vuelven.", fx ({ { Volume, R32, gate ("x.x.x.x.xxxxxxxxx.x.x.x.xxxxxxxx") } }));
add (puerta, "Cortes de cinta", "El sonido se desvanece al final de cada medio compás, como cinta cortada.", fx ({ { Volume, R16, { 1, 1, 1, 1, 1, 0.7f, 0.4f, 0.15f, 1, 1, 1, 1, 0.8f, 0.5f, 0.2f, 0.0f } } }));
add (puerta, "Puerta en tresillos", "Una puerta en tresillos de semicorchea.", fx ({ { Volume, R16T, gate ("xx.xx.x.xx..") } }));
add (puerta, "Bombeo a negras", "Un bombeo profundo en cada negra.", fx ({ { Volume, R16, { 0.1f, 0.45f, 0.8f, 1.0f }, 1.0f } }));
add (puerta, "Bombeo a corcheas", "Un bombeo en cada corchea.", fx ({ { Volume, R32, { 0.15f, 0.6f, 0.9f, 1.0f }, 0.8f } }));
add (puerta, "Morse", "Golpes largos y cortos como un mensaje en morse.", fx ({ { Volume, R32, gate ("xxx.x.xxx...x.x.x.xxx...xxx.xxx.x...x..xxx.x.....") } }));
add (puerta, "Stutter de octavas", "Repeticiones rápidas que saltan a la octava.", fx ({ { Volume, R32, gate ("xx.xx.x.") }, { Pitch, R16, semis ({ 0, 0, 0, 12, 0, 0, 12, 12 }) } }));
add (puerta, "Troceado de filter house", "El sample troceado y repetido de «One More Time» de Daft Punk.",
     fx ({ { Volume, R16, gate ("xxx.xx.xxxx.x.x.") } }));
add (puerta, "Repetición acelerada", "Las repeticiones que se aceleran del «stutter edit» de BT: negras, corcheas, semicorcheas, fusas.",
     fx ({ { Volume, R32, gate ("xxxx....xxxx....xx..xx..xx..xx..x.x.x.x.x.x.x.x.xxxxxxxxxxxxxxxx") } }));
add (puerta, "Troceado de Fred again..", "Cortes de una frase en sitios inesperados con paneo, como los de Fred again.. con sus voces.",
     fx ({ { Volume, R16, gate ("x.x..x.xx..x.x..") }, { Pan, R16, pans ({ 0.0f, 0.0f, -0.4f, 0.0f, 0.0f, 0.4f, 0.0f, 0.0f }) } }));
add (puerta, "Stutter de dubstep melódico", "Cortes rápidos y un filtro que cierra en las repeticiones, como en Seven Lions o Illenium, sin saturar.",
     fx ({ { Volume, R32, gate ("xx..xx..x.x.xxxx") }, { LowPass, R16, cuts ({ 18000, 18000, 6000, 3000 }) } }));
add (puerta, "Picado de Burial", "Golpes sueltos que asoman y desaparecen en una reverb, como los fragmentos de voz de Burial.",
     fx ({ { Volume, R16, gate ("x..x.....x.x....") }, { ReverbSend, R4, { 0.4f } } }));
add (puerta, "Redoble de subida", "El redoble del build de EDM: negras, corcheas, semicorcheas y fusas en dos compases.",
     fx ({ { Volume, R32, gate ("x.......x.......x...x...x...x...x.x.x.x.x.x.x.x.xxxxxxxxxxxxxxxx") } }));
add (puerta, "Puerta irregular", "Una puerta de fusas que nunca cae igual, como en las rítmicas de Squarepusher.",
     fx ({ { Volume, R32, gate ("x.xx.x..xxx.x.xx..x.xxx.") } }));
add (puerta, "Tartamudeo en tresillos", "Repeticiones en tresillos de semicorchea, el tartamudeo del trap y del drill.",
     fx ({ { Volume, R16T, gate ("xx.xx.x.x.x.") } }));
add (puerta, "Puerta de vocal chop", "Cortes cortos de una frase sostenida que la vuelven un ritmo, como los chops de voz del future house.",
     fx ({ { Volume, R16, gate ("x.xx..x.x.xx.x..") } }));
add (puerta, "Huecos de breakdown", "Los dos últimos tiempos de cada compás en silencio: el hueco que prepara la vuelta.",
     fx ({ { Volume, R8, gate ("xxxxxx..") } }));

//==============================================================================
const char* tono = "Tono y octavas";
add (tono, "Octavas de Jarre", "El sonido salta a la octava en cada semicorchea, como las secuencias de Jean-Michel Jarre.",
     fx ({ { Pitch, R16, semis ({ 0, 12 }) } }));
add (tono, "Quinta y octava", "La nota, su quinta y su octava a corcheas: un arpegio de power chord.",
     fx ({ { Pitch, R8, semis ({ 0, 7, 12, 7 }) } }));
add (tono, "Octava abajo en el 1", "El primer tiempo de cada compás baja una octava, como un bajo que refuerza el bombo.",
     fx ({ { Pitch, R4, semis ({ -12, 0, 0, 0 }) } }));
add (tono, "Subida por quintas", "Cuarta, quinta y octava en escalera, para abrir una sección.",
     fx ({ { Pitch, R8, semis ({ 0, 5, 7, 12 }) } }));
add (tono, "Freno de cinta corto", "El último tiempo de cada compás se frena como una cinta parada a mano.",
     fx ({ { Pitch, R16, semis ({ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -1, -3, -6, -10 }) }, { Volume, R16, { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0.85f, 0.6f, 0.3f }, 0.5f } }));
add (tono, "Octavas en tresillos", "La nota, su octava arriba y su octava abajo en tresillos.",
     fx ({ { Pitch, R8T, semis ({ 0, 12, -12 }) } }));
add (tono, "Cielo de octava", "Cada compás par sube una octava y se abre a la reverb, como un coro lejano.",
     fx ({ { Pitch, R2, semis ({ 0, 12 }) }, { ReverbSend, R2, { 0.2f, 0.5f } } }));
add (tono, "Pasos de sub", "Las corcheas pares bajan una octava y se apagan: un bajo que se dobla a sí mismo.",
     fx ({ { Pitch, R8, semis ({ 0, -12 }) }, { LowPass, R8, cuts ({ 18000, 2500 }) } }));
add (tono, "Arpegio de octavas", "Saltos de octava arriba y abajo en semicorcheas, el arpegio de octavas del disco y del house francés.",
     fx ({ { Pitch, R16, semis ({ 0, 12, 0, 12, -12, 0, 12, 0 }) } }));
add (tono, "Cuarta suspendida", "La nota va a su cuarta y a su quinta y vuelve, como un acorde suspendido que se resuelve.",
     fx ({ { Pitch, R4, semis ({ 0, 5, 0, 7 }) } }));

//==============================================================================
const char* transicion = "Transición y glitch";
add (transicion, "Subida de tensión", "Paso alto, reverb y un redoble que sube durante ocho compases.",
     fx ({ { HighPass, R1, ramp (8, 0.0f, cut (2500)), 1.0f }, { ReverbSend, R1, ramp (8, 0.0f, 0.65f), 1.0f },
           { Volume, R32, gate ("xxxxxxxx........xxxx....xxxx....xx..xx..xx..xx..x.x.x.x.x.x.x.x.") } }));
add (transicion, "Bajada", "El filtro se cierra y el tono baja una octava, para salir de una sección.",
     fx ({ { LowPass, R2, ramp (8, cut (18000), cut (200)), 1.0f }, { Pitch, R4, semis ({ 0, 0, 0, 0, -1, -2, -3, -5, -7, -8, -10, -12 }) } }));
add (transicion, "Glitch digital", "Cortes, saltos de octava y ecos al azar, el glitch del IDM.",
     fx ({ { Volume, R32, gate ("xx.x.xxx..x.xx.xxx.x..xxx.x.x..x") }, { Pitch, R16, semis ({ 0, 12, 0, -12, 7, 0, 0, 12, -5, 0, 12, 0, 0, -12, 7, 12 }) },
           { DelaySend, R16, gate ("..o....o...o..o.") } }));
add (transicion, "Parada de cinta", "El sonido se frena como una cinta y se apaga al final de cada compás.",
     fx ({ { Pitch, R16, semis ({ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -1, -2, -4, -7, -10, -12 }) },
           { Volume, R16, { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0.9f, 0.75f, 0.55f, 0.3f, 0.05f }, 0.5f } }));
add (transicion, "Repetición de final", "El final del compás se repite y se manda al eco.", fx ({ { Volume, R32, gate ("xxxxxxxxxxxxxxxxxxxxxxxxx.x.x.x.") }, { DelaySend, R8, gate ("......--") } }));
add (transicion, "Saltos de octava", "La nota salta de octava a corcheas.", fx ({ { Pitch, R8, semis ({ 0, 12, 0, -12, 0, 12, 7, 0 }) } }));
add (transicion, "Subida de festival", "El build de EDM en cuatro compases: el paso alto sube, la reverb crece y la puerta se acelera hasta el drop.",
     fx ({ { HighPass, R2, ramp (8, 0.0f, cut (1500)), 1.0f }, { ReverbSend, R2, ramp (8, 0.05f, 0.6f), 1.0f },
           { Volume, R32, gate ("x.......x.......x...x...x...x...x.x.x.x.x.x.x.x.xxxxxxxxxxxxxxxx") } }));
add (transicion, "Bajada tras el drop", "El filtro se cierra en dos compases y el sonido se aleja en la reverb, para el breakdown.",
     fx ({ { LowPass, R4, ramp (8, cut (18000), cut (300)), 1.0f }, { ReverbSend, R4, ramp (8, 0.0f, 0.55f), 1.0f } }));
add (transicion, "Silencio antes del drop", "El último tiempo de cada cuatro compases se queda en silencio, el hueco antes del drop.",
     fx ({ { Volume, R4, gate ("xxxxxxxxxxxxxxx.") } }));
add (transicion, "Subida con paneo", "El paso alto sube mientras el sonido gira cada vez más deprisa.",
     fx ({ { HighPass, R1, ramp (4, 0.0f, cut (1200)), 1.0f }, { Pan, R8, pans ({ -0.3f, 0.3f, -0.5f, 0.5f, -0.7f, 0.7f, -0.9f, 0.9f }) } }));
add (transicion, "Apertura de ocho compases", "El paso bajo se abre durante ocho compases, de casi nada a todo.",
     fx ({ { LowPass, R1, ramp (8, cut (200), cut (18000)), 1.0f } }));
add (transicion, "Barrido de paso alto", "El paso alto sube durante ocho compases hasta dejar sólo el aire.",
     fx ({ { HighPass, R1, ramp (8, 0.0f, cut (3000)), 1.0f } }));
add (transicion, "Freno al final de la frase", "Cuatro compases normales y el último tiempo frenado como un tocadiscos.",
     fx ({ { Pitch, R16, [] { std::vector<float> v (64, st (0)); const int d[] = { -1, -3, -6, -10 }; for (int k = 0; k < 4; ++k) v[(size_t) (60 + k)] = st (d[k]); return v; }() },
           { Volume, R16, [] { std::vector<float> v (64, 1.0f); v[61] = 0.8f; v[62] = 0.5f; v[63] = 0.2f; return v; }(), 0.5f } }));
add (transicion, "Glitch sin ruido", "Cortes de fusa, paneo al azar y ecos, como los detalles de Aphex Twin, sin saturar nada.",
     fx ({ { Volume, R32, gate ("xx.x..xxx.x.xx..") }, { Pan, R32, pans ({ -0.7f, 0.3f, 0.8f, -0.2f, 0.0f, 0.6f, -0.5f }) }, { DelaySend, R16, gate ("...o.....o....-.") } }));
add (transicion, "Lanzamiento final", "El último compás se manda al eco y a la reverb y se apaga: un final de canción.",
     fx ({ { DelaySend, R1, { 0.0f, 0.0f, 0.0f, 0.5f } }, { ReverbSend, R1, { 0.0f, 0.0f, 0.0f, 0.5f } }, { Volume, R4, { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0.8f, 0.6f, 0.4f, 0.2f }, 1.0f } }));
add (transicion, "Rebobinado", "Un instante de rebobinado al final del compás: la nota sube y baja de golpe.",
     fx ({ { Pitch, R32, [] { std::vector<float> v (32, st (0)); const int d[] = { 12, 7, 0, -5, -12, -5 }; for (int k = 0; k < 6; ++k) v[(size_t) (26 + k)] = st (d[k]); return v; }() } }));

//==============================================================================
const char* texturas = "Texturas y ambientes";
add (texturas, "Nube de reverb", "La reverb sube y baja a negras y el filtro se abre cada compás.",
     fx ({ { ReverbSend, R4, { 0.2f, 0.45f, 0.65f, 0.45f, 0.3f, 0.6f, 0.65f, 0.4f }, 1.0f }, { LowPass, R1, cuts ({ 3000, 8000 }), 1.0f } }));
add (texturas, "Ecos dispersos", "Ecos sueltos que caen donde no se esperan.", fx ({ { DelaySend, R16, gate ("o......-...o....o.....-.......o.") } }));
add (texturas, "Catedral a tiempo", "La reverb se abre en el 2 y en el 4 con el filtro que se oscurece.", fx ({ { ReverbSend, R4, gate (".-.-") }, { LowPass, R4, cuts ({ 18000, 6000, 18000, 4000 }), 0.5f } }));
add (texturas, "Marea", "Filtro, volumen y posición se mueven despacio, como olas.", fx ({ { LowPass, R1, cuts ({ 900, 6000, 2000, 12000 }), 1.0f }, { Volume, R1, { 0.7f, 1.0f, 0.8f, 1.0f }, 1.0f },
                                                                     { Pan, R1, pans ({ -0.3f, 0.3f, 0.0f }), 1.0f } }));
add (texturas, "Destellos", "Octavas y quintas que se abren a la reverb en cada negra.", fx ({ { Pitch, R4, semis ({ 0, 12, 7, 12 }), 0.0f }, { ReverbSend, R4, { 0.5f } } }));
add (texturas, "Granos de luz", "Golpes de volumen suaves a fusas y una reverb que los junta, como un pad granular.",
     fx ({ { Volume, R32, gate ("x-ox-xo-x-oxx-o-"), 0.3f }, { ReverbSend, R4, { 0.45f } } }));
add (texturas, "Lluvia estéreo", "Cada fusa cae en un sitio distinto, con el sonido apagado y algo de reverb, como lluvia en una ventana.",
     fx ({ { Pan, R32, pans ({ -0.5f, 0.6f, -0.2f, 0.3f, 0.8f, -0.7f, 0.1f, -0.4f, 0.5f }) }, { LowPass, R4, cuts ({ 5000 }) }, { ReverbSend, R4, { 0.35f } } }));
add (texturas, "Bruma", "Un filtro que se mueve muy despacio dentro de una reverb siempre abierta.",
     fx ({ { LowPass, R1, cuts ({ 1500, 4000, 2500, 6000 }), 1.0f }, { ReverbSend, R4, { 0.5f } } }));
add (texturas, "Océano", "Volumen y paso alto suben y bajan como olas que llegan a la orilla.",
     fx ({ { Volume, R1, wave (8, 0.8f, 0.2f), 1.0f }, { HighPass, R1, cuts ({ 20, 300, 60, 500, 20, 200, 80, 400 }), 1.0f } }));
add (texturas, "Campanas lejanas", "Eco y reverb que se alternan en cada negra: el sonido suena lejos, en otra sala.",
     fx ({ { DelaySend, R4, gate ("o.o.") }, { ReverbSend, R4, gate (".o.-") }, { LowPass, R4, cuts ({ 7000 }) } }));

//==============================================================================
const char* sutiles = "Sutiles";
add (sutiles, "Movimiento sutil", "El filtro se mueve poco por arriba: vida sin que se note el efecto.", fx ({ { LowPass, R2, cuts ({ 5000, 9000, 14000, 9000, 6000, 12000, 16000, 8000 }), 1.0f } }));
add (sutiles, "Vaivén suave", "Un vaivén de volumen muy pequeño en negras.", fx ({ { Volume, R4, { 1.0f, 0.82f, 0.92f, 0.82f }, 0.7f } }));
add (sutiles, "Aire en los tiempos", "Un paso alto ligero y un poco de reverb en los contratiempos.", fx ({ { HighPass, R4, cuts ({ 20, 120, 20, 160 }), 0.6f }, { ReverbSend, R8, gate ("...o...o") } }));
add (sutiles, "Eco discreto", "Un solo eco suave al final de cada dos compases.", fx ({ { DelaySend, R4, { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.5f } } }));
add (sutiles, "Respiro estéreo", "El sonido se mueve un poco a cada lado cada compás.", fx ({ { Pan, R1, pans ({ -0.25f, 0.25f }), 1.0f } }));
add (sutiles, "Respiración de filtro", "El filtro baja apenas cada dos compases, como un músico que toca más suave.",
     fx ({ { LowPass, R1, cuts ({ 14000, 8000 }), 1.0f } }));
add (sutiles, "Vaivén de cinta", "Una ondulación de volumen lentísima, como una cinta vieja.",
     fx ({ { Volume, R2, { 1.0f, 0.8f }, 1.0f } }));
add (sutiles, "Aire de R&B", "La reverb crece un poco en cada compás par, como en las mezclas del R&B de Frank Ocean.",
     fx ({ { ReverbSend, R2, { 0.15f, 0.3f }, 1.0f } }));
add (sutiles, "Toque de eco en el 4", "Un eco pequeño en el último tiempo de cada compás.", fx ({ { DelaySend, R4, gate ("...o") } }));
add (sutiles, "Paneo suave en tresillos", "El sonido va un poco a cada lado en tresillos de corchea: da vida y anchura sin que se note.",
     fx ({ { Pan, R8T, pans ({ -0.3f, 0.0f, 0.3f }), 1.0f } }));

//==============================================================================
const char* extremos = "Intensos y experimentales";
add (extremos, "Despiece rítmico", "Cortes, paso alto y filtro a la vez: el sonido se desmonta en ritmo sin saturar.",
     fx ({ { Volume, R16, gate ("xx.xx.xxxx.xx.x.") }, { HighPass, R16, cuts ({ 20, 600, 20, 20, 900, 20, 300, 20 }) }, { LowPass, R8, cuts ({ 18000, 3000, 9000, 1200 }) } }));
add (extremos, "Caos controlado", "Tono, paneo y filtro con longitudes distintas que nunca coinciden.",
     fx ({ { Pitch, R16, semis ({ 0, 7, -5, 12, 0 }) }, { Pan, R16, pans ({ -0.9f, 0.4f, 0.9f, -0.3f, 0.0f, 0.7f, -0.6f }) },
           { LowPass, R16, cuts ({ 400, 9000, 1500, 18000, 700, 3000, 12000, 900, 5000, 2000, 15000 }) } }));
add (extremos, "Máquina rota", "Cortes, saltos de tono y ecos de una máquina que falla.",
     fx ({ { Volume, R32, gate ("xx.x.xxx.x..x") }, { Pitch, R16, semis ({ 0, -12, 0, 12, -7, 0, 5 }) }, { DelaySend, R8, gate ("o.-.o..-") } }));
add (extremos, "Agujero negro", "Reverb que crece, filtro que se cierra y la octava de abajo: el sonido se hunde.",
     fx ({ { ReverbSend, R2, { 0.4f, 0.65f } }, { LowPass, R1, cuts ({ 12000, 3000, 900, 300 }), 1.0f }, { Pitch, R1, semis ({ 0, 0, -12, -12 }) } }));
