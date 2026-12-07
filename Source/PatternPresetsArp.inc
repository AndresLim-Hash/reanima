// The 200 ARP · SEQ presets (06-12-2026), included in makeArp (PatternPresets.cpp): 100 for the arpeggiator (Arp) and
// 100 for the sequencer (Seq). Each follows a real case: how an instrument, a style or an artist plays. The notes are
// degrees of the key, so every one plays in the key that is set. add (builder) after its .why ("...").

//==============================================================================
// ARPEGIADOR (100)
const char* arps = "Arpegios";
{ ArpBuilder b (arps, "Subida clásica");       b.arp (Up, A16, 2).why ("El arpegio de siempre: las notas del acorde de abajo arriba por dos octavas."); add (b); }
{ ArpBuilder b (arps, "Bajada clásica");       b.arp (Down, A16, 2).why ("Las notas del acorde de arriba abajo por dos octavas."); add (b); }
{ ArpBuilder b (arps, "Sube y baja");          b.arp (UpDown, A16, 2).vel ({ 115, 85, 95, 85 }).why ("Sube y baja por el acorde, con el primero de cada grupo acentuado."); add (b); }
{ ArpBuilder b (arps, "Cascada lenta");        b.arp (Down, A8, 3).gate (150).vel ({ 120, 110, 100, 90, 80, 70 }).why ("Cae despacio por tres octavas dejando sonar cada nota."); add (b); }
{ ArpBuilder b (arps, "Ola en tresillos");     b.arp (DownUp, A8T, 2).why ("Baja y sube en tresillos de corchea, como una ola."); add (b); }
{ ArpBuilder b (arps, "Subida con quinta");    b.arp (Up, A16, 2).notes ({ 0, 0, 0, 4 }).why ("Cada cuarta nota sube una quinta en la escala: el acorde se abre."); add (b); }
{ ArpBuilder b (arps, "Arpegio de acordes");   b.arp (Chord, A4, 1).gates ({ 0.9f }).vel ({ 110, 80 }).why ("El acorde entero en cada negra, el primero más fuerte."); add (b); }
{ ArpBuilder b (arps, "Preludio barroco");     b.arp (Up, A16, 2).vel ({ 110, 80, 90, 80 }).gates ({ 0.8f }).why ("El acorde desplegado en semicorcheas por dos octavas, como el Preludio en Do de Bach."); add (b); }
{ ArpBuilder b (arps, "Nocturno");             b.arp (UpDown, A8T, 3).gate (140).vel ({ 100, 78, 84, 90, 80, 74 }).why ("Arpegios amplios en tresillos con pedal, como la mano izquierda de los nocturnos de Chopin."); add (b); }
{ ArpBuilder b (arps, "Arpegio de guitarra clásica"); b.arp (AsPlayed, A8T, 1).vel ({ 110, 75, 85 }).gate (130).why ("Pulgar, índice y medio en tresillos, como en la guitarra de Tárrega: suena en el orden en que tocas las notas."); add (b); }
{ ArpBuilder b (arps, "Arpa");                 b.arp (Up, A16T, 3).gate (160).vel ({ 88, 94, 100, 106, 112, 118 }).why ("Un arpegio de arpa que sube por tres octavas y deja vibrar las cuerdas."); add (b); }
{ ArpBuilder b (arps, "Glissando de arpa");    b.arp (Up, A32, 3).gate (180).vel ({ 70, 80, 90, 100, 110, 120, 127, 100 }).why ("El barrido rápido de arpa de las bandas sonoras de Hollywood, en fusas."); add (b); }
{ ArpBuilder b (arps, "Arpegio de balada pop"); b.arp (UpDown, A8, 2).gate (120).vel ({ 105, 80, 90, 80 }).why ("La mano izquierda de las baladas de piano de Elton John y de Coldplay."); add (b); }

const char* trance = "Trance y progresivo";
{ ArpBuilder b (trance, "Trance clásico");     b.arp (Up, A16, 3).gates ({ 0.5f }).vel ({ 127, 90, 100, 90 }).why ("El arpegio de tres octavas del trance de finales de los 90 (Paul van Dyk, ATB)."); add (b); }
{ ArpBuilder b (trance, "Uplifting");          b.arp (UpDown, A16, 2).gates ({ 0.6f }).vel ({ 120, 85, 95, 85, 110, 85, 95, 85 }).why ("Sube y baja con acentos, el arpegio emotivo del uplifting trance de Armin van Buuren."); add (b); }
{ ArpBuilder b (trance, "Rodante progresivo"); b.arp (Up, A16, 1).on ("xxx.xx.xxx.xx.x.").gates ({ 0.45f }).why ("Un arpegio con huecos que rueda, como en el progressive house de Sasha y Digweed."); add (b); }
{ ArpBuilder b (trance, "Arpegio emotivo");    b.arp (Down, A16, 2).gates ({ 0.7f }).vel ({ 115, 80, 95, 80 }).why ("Cae por el acorde con las notas largas, como en el trance de Above & Beyond."); add (b); }
{ ArpBuilder b (trance, "Arpegio en terceras"); b.arp (Up, A16, 2).notes ({ 0, 2 }).why ("Cada segunda nota sube una tercera en la escala: el arpegio se llena de terceras."); add (b); }
{ ArpBuilder b (trance, "Trance en tresillos"); b.arp (Up, A16T, 2).gates ({ 0.5f }).why ("Un arpegio en tresillos de semicorchea que galopa contra el bombo."); add (b); }
{ ArpBuilder b (trance, "Galope de himno");    b.arp (UpDown, A16, 3).on ("x.xxx.xxx.xxx.xx").why ("El galope por tres octavas de los himnos de Tiësto."); add (b); }
{ ArpBuilder b (trance, "Psytrance");          b.arp (AsPlayed, A16, 1).on (".xxx").gates ({ 0.35f }).vel ({ 1, 127, 90, 100 }).why ("Las tres semicorcheas tras cada bombo del psytrance (Infected Mushroom, Astrix)."); add (b); }
{ ArpBuilder b (trance, "Arpegio ácido de trance"); b.arp (Up, A16, 2).oct ({ 0, 0, 1, 0 }).gates ({ 0.4f, 0.4f, 1.2f, 0.4f }).why ("Un arpegio con saltos de octava y notas ligadas, como la 303 en el trance de Hardfloor."); add (b); }
{ ArpBuilder b (trance, "Corcheas de Pryda");  b.arp (Up, A8, 2).gates ({ 0.9f }).vel ({ 110, 90 }).why ("Corcheas largas que suben dos octavas, como en el progresivo de Eric Prydz."); add (b); }

const char* synthwave = "Synthwave y años 80";
{ ArpBuilder b (synthwave, "Arpegio de serie ochentera"); b.arp (UpDown, A8, 2).gates ({ 0.8f }).why ("Sube y baja en corcheas, como el tema de «Stranger Things» de Kyle Dixon y Michael Stein."); add (b); }
{ ArpBuilder b (synthwave, "Arpegio de persecución"); b.arp (Up, A16, 3).gates ({ 0.5f }).why ("Los sintes rápidos de las persecuciones del cine de los 80 (Harold Faltermeyer, Jan Hammer)."); add (b); }
{ ArpBuilder b (synthwave, "Arpegio de Kavinsky"); b.arp (Down, A16, 2).gates ({ 0.6f }).vel ({ 120, 85, 95, 85 }).why ("Cae por el acorde en semicorcheas con acento, como en «Nightcall» y el synthwave de Kavinsky."); add (b); }
{ ArpBuilder b (synthwave, "Synthpop");        b.arp (Up, A8, 1).on ("xxxxxxx.").gates ({ 0.5f }).why ("Corcheas cortas con un hueco al final, como en Depeche Mode y Pet Shop Boys."); add (b); }
{ ArpBuilder b (synthwave, "Galope italo");    b.arp (Up, A16, 2).on ("x.xxx.xxx.xxx.xx").oct ({ 0, 1, 0, 0 }).why ("El galope con octavas del italo disco y de Giorgio Moroder."); add (b); }
{ ArpBuilder b (synthwave, "Arpegio de Vangelis"); b.arp (UpDown, A8T, 2).gate (160).why ("Arpegios lentos en tresillos con mucho pedal, como en las bandas sonoras de Vangelis."); add (b); }
{ ArpBuilder b (synthwave, "Darksynth");       b.arp (Down, A16, 1).oct ({ 0, 0, -1, 0 }).gates ({ 0.4f }).why ("Un arpegio oscuro con una octava abajo, como en Perturbator y Carpenter Brut."); add (b); }
{ ArpBuilder b (synthwave, "Outrun");          b.arp (UpDown, A16, 3).gates ({ 0.55f }).vel ({ 127, 80, 100, 80, 115, 80, 100, 80 }).why ("Tres octavas arriba y abajo con acentos, el arpegio del outrun (The Midnight, FM-84)."); add (b); }
{ ArpBuilder b (synthwave, "Acordes de sinte rockero"); b.arp (Chord, A8, 1).on ("..x..x.x").gates ({ 0.6f }).why ("Acordes sincopados como el sintetizador de «Jump» de Van Halen."); add (b); }
{ ArpBuilder b (synthwave, "Arpegio new wave"); b.arp (UpDown, A16, 1).gates ({ 0.4f }).vel ({ 110, 80 }).why ("Un arpegio corto y nervioso, como en Duran Duran y la new wave."); add (b); }

const char* pop = "Pop y EDM";
{ ArpBuilder b (pop, "Arpegio synth-pop actual"); b.arp (Up, A16, 2).gates ({ 0.5f }).vel ({ 120, 85, 100, 85 }).why ("Semicorcheas cortas y acentuadas por dos octavas, como el sinte de «Blinding Lights» de The Weeknd."); add (b); }
{ ArpBuilder b (pop, "Pluck de future bass"); b.arp (Chord, A16, 1).on ("x..x..x...x..x..").gates ({ 0.3f }).why ("Acordes picados en 3-3-2, como en Flume y Porter Robinson."); add (b); }
{ ArpBuilder b (pop, "Marimba tropical");     b.arp (UpDown, A16, 1).on ("x..x..x.x..x..x.").gates ({ 0.4f }).why ("El patrón de marimba del tropical house de Kygo."); add (b); }
{ ArpBuilder b (pop, "Piano en 3-3-2");       b.arp (Down, A8, 1).vel ({ 120, 80, 80, 110, 80, 80, 100, 80 }).why ("Corcheas que caen con acentos en 3-3-2, como el piano de «Clocks» de Coldplay."); add (b); }
{ ArpBuilder b (pop, "Riff de piano de Avicii"); b.arp (AsPlayed, A16, 1).on ("x.xx.xx.x.x.xx.x").gates ({ 0.5f }).why ("Un riff sincopado de semicorcheas como los de Avicii: suena en el orden en que tocas."); add (b); }
{ ArpBuilder b (pop, "Contratiempo de dos octavas"); b.arp (Up, A8, 2).on (".x").gates ({ 0.5f }).why ("Notas en los contratiempos que suben dos octavas, como en el house pop de Calvin Harris."); add (b); }
{ ArpBuilder b (pop, "Pluck de big room");    b.arp (Down, A16, 2).on ("x.xx.x.xx.xx.x.x").gates ({ 0.3f }).why ("El pluck cortito y sincopado del big room de Martin Garrix."); add (b); }
{ ArpBuilder b (pop, "Acordes de garage");    b.arp (Chord, A16, 1).on ("x..x...x..x.....").gates ({ 0.5f }).swing (30).why ("Acordes con swing en sitios inesperados, como en el UK garage de Disclosure."); add (b); }
{ ArpBuilder b (pop, "Arpegio de disco robot"); b.arp (Up, A16, 2).swing (25).vel ({ 115, 80, 95, 80 }).why ("Un arpegio con swing de disco, como en «Digital Love» de Daft Punk."); add (b); }
{ ArpBuilder b (pop, "Arpegio de ODESZA");    b.arp (UpDown, A8T, 2).gates ({ 0.6f }).vel ({ 110, 85, 95 }).why ("Tresillos amplios y luminosos, como en el electrónico cinematográfico de ODESZA."); add (b); }

const char* chip = "Chiptune y videojuegos";
{ ArpBuilder b (chip, "Acorde de NES");       b.arp (Up, A32, 1).gates ({ 0.9f }).why ("El acorde hecho arpegio rapidísimo del chip de la NES: así sonaban los acordes con un solo canal."); add (b); }
{ ArpBuilder b (chip, "Acorde de Game Boy");  b.arp (UpDown, A32, 1).why ("El arpegio de fusas arriba y abajo de la Game Boy."); add (b); }
{ ArpBuilder b (chip, "Arpegio de C64");      b.arp (DownUp, A32, 2).why ("Los arpegios de dos octavas del SID del Commodore 64 (Rob Hubbard, Martin Galway)."); add (b); }
{ ArpBuilder b (chip, "Fanfarria de nivel");  b.arp (Up, A16T, 2).gates ({ 0.8f }).why ("La subida en tresillos al pasar de nivel."); add (b); }
{ ArpBuilder b (chip, "Arpegio de mazmorra"); b.arp (Down, A8, 2).gates ({ 0.7f }).why ("Un arpegio que baja despacio, como en las mazmorras de las músicas de Koji Kondo."); add (b); }
{ ArpBuilder b (chip, "Arpegio de jefe final"); b.arp (Up, A16, 1).oct ({ 0, 1, 0, -1 }).gates ({ 0.5f }).why ("Saltos de octava tensos para el combate final."); add (b); }
{ ArpBuilder b (chip, "Arpegio de menú");     b.arp (UpDown, A8, 2).vel ({ 100, 70 }).why ("Un arpegio tranquilo para la pantalla de inicio."); add (b); }
{ ArpBuilder b (chip, "Arpegio de bonus");    b.arp (Up, A16, 3).gates ({ 0.4f }).why ("Una carrera rápida por tres octavas, la del bonus."); add (b); }

const char* minimalArp = "Minimalismo";
{ ArpBuilder b (minimalArp, "Figura de Glass");  b.arp (UpDown, A8T, 1).why ("Tres notas que suben y bajan sin parar en tresillos, como en Philip Glass."); add (b); }
{ ArpBuilder b (minimalArp, "Arpegio de Einaudi"); b.arp (Up, A8, 2).gate (150).vel ({ 95, 75, 80, 75 }).why ("Corcheas tranquilas por dos octavas con pedal, como en los pianos de Ludovico Einaudi."); add (b); }
{ ArpBuilder b (minimalArp, "Arpegio de Nils Frahm"); b.arp (AsPlayed, A16, 1).gate (120).vel ({ 100, 70, 85, 70 }).why ("Semicorcheas suaves y repetidas en el orden en que tocas, como en Nils Frahm."); add (b); }
{ ArpBuilder b (minimalArp, "Piano postclásico"); b.arp (Up, A4, 1).gate (160).vel ({ 90, 80 }).why ("Negras largas que se pisan, como en los pianos de Max Richter."); add (b); }

const char* ritmicos = "Patrones rítmicos";
{ ArpBuilder b (ritmicos, "Síncopa");          b.arp (Up, A16, 2).on ("x..x..x...x..x..").why ("El arpegio en un ritmo sincopado de 3-3-4-3-3."); add (b); }
{ ArpBuilder b (ritmicos, "Tresillo 3-3-2");   b.arp (UpDown, A16, 1).on ("x..x..x.").vel ({ 120, 1, 1, 100, 1, 1, 110, 1 }).why ("El 3-3-2 del pop latino y el reguetón."); add (b); }
{ ArpBuilder b (ritmicos, "Galope");           b.arp (Up, A16, 2).on ("x.xxx.xxx.xxx.xx").vel ({ 120, 1, 80, 90 }).why ("Corchea y dos semicorcheas, el galope del rock."); add (b); }
{ ArpBuilder b (ritmicos, "Funk");             b.arp (AsPlayed, A16, 1).on ("x.xxx.x..xx.x.xx").gates ({ 0.3f }).swing (20).vel ({ 120, 70, 90, 70 }).why ("Notas cortas con swing, como una guitarra de funk."); add (b); }
{ ArpBuilder b (ritmicos, "Contratiempo house"); b.arp (Up, A8, 1).on (".x").gates ({ 0.4f }).why ("Cada contratiempo, como los acordes del house."); add (b); }
{ ArpBuilder b (ritmicos, "Dembow");           b.arp (Down, A16, 1).on ("x..x..x.x..x..x.").gates ({ 0.35f }).why ("El ritmo del dembow del reguetón."); add (b); }
{ ArpBuilder b (ritmicos, "Shuffle");          b.arp (Up, A8, 2).swing (60).gates ({ 0.5f }).why ("Corcheas con swing de shuffle."); add (b); }
{ ArpBuilder b (ritmicos, "Clave 2-3");        b.arp (UpDown, A16, 2).on ("..x.x...x..x..x.").why ("La clave 2-3 de la salsa."); add (b); }
{ ArpBuilder b (ritmicos, "Skank de reggae");  b.arp (Chord, A8, 1).on (".x").gates ({ 0.25f }).why ("El acorde corto en cada contratiempo, el skank del reggae de Bob Marley."); add (b); }
{ ArpBuilder b (ritmicos, "Rasgueo de Nile Rodgers"); b.arp (Chord, A16, 1).on ("x.xx.x.xx.x.x.xx").gates ({ 0.2f }).vel ({ 120, 70, 90, 80 }).why ("Los acordes picados en semicorcheas de la guitarra de Nile Rodgers en Chic."); add (b); }
{ ArpBuilder b (ritmicos, "Guitarra de afrobeat"); b.arp (AsPlayed, A16, 1).on ("x.xx.xx.x.xx.xx.").gates ({ 0.3f }).why ("La guitarra entrecortada del afrobeat de Fela Kuti."); add (b); }
{ ArpBuilder b (ritmicos, "Acompañamiento de bossa"); b.arp (Chord, A16, 1).on ("x..x..x...x..x..").gates ({ 0.4f }).vel ({ 90, 70 }).why ("Los acordes sincopados de la guitarra de bossa nova de João Gilberto."); add (b); }
{ ArpBuilder b (ritmicos, "Golpes de gospel"); b.arp (Chord, A8, 1).on ("x..x.x..").gates ({ 0.5f }).why ("Acordes de órgano y piano en los golpes del gospel y del soul."); add (b); }
{ ArpBuilder b (ritmicos, "Rasgueo de reguetón"); b.arp (Chord, A16, 1).on ("x..x..x.x..x..x.").gates ({ 0.3f }).why ("El acorde en el ritmo del dembow, como las guitarras del reguetón."); add (b); }

const char* cine = "Ambient y cine";
{ ArpBuilder b (cine, "Ostinato de Zimmer");  b.arp (Up, A8, 1).gate (120).vel ({ 110, 80, 90 }).why ("Un ostinato de corcheas que se repite con paciencia, como «Time» de Hans Zimmer."); add (b); }
{ ArpBuilder b (cine, "Órgano espacial");     b.arp (UpDown, A8, 3).gate (140).why ("El órgano de tubos que arpegia por tres octavas en «Interstellar»."); add (b); }
{ ArpBuilder b (cine, "Arpegio de Thomas Newman"); b.arp (RandomOrder, A16, 2).chance ({ 1.0f, 0.5f, 0.7f, 0.4f }).gates ({ 0.6f }).vel ({ 95, 70, 85, 65 }).why ("Notas sueltas y delicadas que no siempre suenan, como en las bandas sonoras de Thomas Newman."); add (b); }
{ ArpBuilder b (cine, "Arpegio de Ólafur Arnalds"); b.arp (Up, A8T, 2).gate (150).vel ({ 90, 70, 75 }).why ("Tresillos suaves con pedal, como en el piano de Ólafur Arnalds."); add (b); }
{ ArpBuilder b (cine, "Notas suspendidas");   b.arp (RandomOrder, A8, 2).chance ({ 0.8f, 0.4f }).gate (160).why ("Notas largas al azar que se superponen, para un fondo que flota."); add (b); }
{ ArpBuilder b (cine, "Cascada de cristal");  b.arp (Down, A32, 3).gates ({ 0.8f }).vel ({ 90, 75, 65, 55 }).why ("Una caída rapidísima y suave por tres octavas, como agua o cristal."); add (b); }
{ ArpBuilder b (cine, "Arpegio de Max Richter"); b.arp (DownUp, A4, 2).gate (180).vel ({ 85, 75 }).why ("Negras largas que bajan y suben, el pulso lento de las cuerdas de Max Richter."); add (b); }
{ ArpBuilder b (cine, "Lluvia de notas");     b.arp (RandomOrder, A16T, 3).chance ({ 0.5f }).gates ({ 0.6f }).why ("Notas al azar en tresillos que caen como gotas."); add (b); }

const char* repetidasArp = "Notas repetidas";
{ ArpBuilder b (repetidasArp, "Doble golpe");  b.arp (Up, A8, 2).rat ({ 2 }).why ("Cada nota del arpegio, dos veces."); add (b); }
{ ArpBuilder b (repetidasArp, "Repeticiones crecientes"); b.arp (Up, A4, 2).rat ({ 1, 2, 3, 4 }).gates ({ 0.8f }).why ("Una, dos, tres y cuatro repeticiones por nota."); add (b); }
{ ArpBuilder b (repetidasArp, "Ratchet de techno"); b.arp (Up, A8, 1).rat ({ 1, 1, 2, 1, 1, 3, 1, 4 }).gates ({ 0.4f }).why ("Los redobles («ratchets») de los secuenciadores modulares del techno."); add (b); }
{ ArpBuilder b (repetidasArp, "Arpegio con redobles"); b.arp (UpDown, A16, 2).rat ({ 1, 1, 1, 2 }).why ("Un redoble en cada cuarta nota, como en el trap melódico."); add (b); }

const char* dinamica = "Velocidad y duración";
{ ArpBuilder b (dinamica, "Acentos");          b.arp (Up, A16, 2).vel ({ 127, 55, 80, 55, 100, 55, 80, 55 }).why ("Acentos fuerte, débil y medio en cada grupo."); add (b); }
{ ArpBuilder b (dinamica, "Crescendo");        b.arp (UpDown, A16, 2).vel ({ 30, 36, 42, 49, 56, 63, 70, 77, 84, 91, 98, 105, 112, 118, 123, 127 }).why ("Cada compás crece de suave a fuerte."); add (b); }
{ ArpBuilder b (dinamica, "Staccato");         b.arp (UpDown, A16, 2).gates ({ 0.15f }).why ("Notas muy cortas y picadas."); add (b); }
{ ArpBuilder b (dinamica, "Legato largo");     b.arp (Up, A8, 1).gates ({ 1.8f }).gate (150).why ("Notas que se pisan unas a otras."); add (b); }
{ ArpBuilder b (dinamica, "Corto y largo");    b.arp (Down, A8, 2).gates ({ 0.2f, 1.0f }).vel ({ 90, 120 }).why ("Una nota corta y otra larga, alternadas."); add (b); }

const char* movimientoArp = "Movimiento y variación";
{ ArpBuilder b (movimientoArp, "Probabilidad"); b.arp (RandomOrder, A16, 2).chance ({ 1.0f, 0.6f, 0.8f, 0.5f }).why ("Orden al azar y notas que a veces no suenan: nunca igual dos veces."); add (b); }
{ ArpBuilder b (movimientoArp, "Deriva polirrítmica"); b.arp (Up, A16, 2).on ("xx.xx.x").notes ({ 0, 2, 0, 4, -1 }).vel ({ 120, 80, 95 }).why ("Ritmo de 7, notas de 5 y acentos de 3: se desplazan entre sí."); add (b); }
{ ArpBuilder b (movimientoArp, "Octavas que saltan"); b.arp (Up, A16, 1).oct ({ 0, 1, 0, -1, 2 }).why ("Cada nota a una octava distinta."); add (b); }
{ ArpBuilder b (movimientoArp, "Arpegio que se desvanece"); b.arp (Up, A16, 2).chance ({ 1.0f, 0.9f, 0.8f, 0.7f, 0.6f, 0.5f, 0.4f, 0.3f }).why ("Las notas se van perdiendo a lo largo de cada grupo."); add (b); }
{ ArpBuilder b (movimientoArp, "Octavas al azar"); b.arp (RandomOrder, A16, 3).gates ({ 0.5f }).why ("Notas del acorde al azar por tres octavas."); add (b); }

const char* complejosArp = "Complejos";
{ ArpBuilder b (complejosArp, "Cinco contra cuatro"); b.arp (Up, A16, 2).on ("xx.x.").notes ({ 0, 2, 0, 4 }).oct ({ 0, 0, 1 }).why ("Ritmo de 5, notas de 4 y octavas de 3."); add (b); }
{ ArpBuilder b (complejosArp, "Arpegio con giros"); b.arp (AsPlayed, A16, 2).notes ({ 0, 2, -1, 4, 0, 1 }).rat ({ 1, 1, 1, 2, 1, 1, 3, 1 }).why ("Adornos de la escala y redobles sobre el acorde."); add (b); }
{ ArpBuilder b (complejosArp, "Siete contra cuatro"); b.arp (Up, A16, 2).notes ({ 0, 0, 2, 0, 0, 4, 0 }).on ("xxx.").why ("Siete notas sobre un ritmo de cuatro: la frase tarda siete compases en volver."); add (b); }
{ ArpBuilder b (complejosArp, "Arpegio en cinco por cuatro"); b.arp (UpDown, A8, 2).on ("xxxxxxxxx.").vel ({ 120, 80, 80, 110, 80, 120, 80, 80, 110, 80 }).why ("Diez corcheas por frase en 3+2, el compás de «Take Five» de Dave Brubeck."); add (b); }

const char* resoluciones = "Resoluciones";
{ ArpBuilder b (resoluciones, "Redondas");     b.arp (Up, A1, 1).gates ({ 1.0f }).why ("Una nota larga en cada compás: el acorde se despliega muy despacio."); add (b); }
{ ArpBuilder b (resoluciones, "Negras con puntillo"); b.arp (Up, A4d, 2).why ("Negras con puntillo: tres notas cada dos compases y una cuarta."); add (b); }
{ ArpBuilder b (resoluciones, "Tresillos de negra"); b.arp (UpDown, A4T, 2).why ("Tres notas cada blanca."); add (b); }
{ ArpBuilder b (resoluciones, "Corcheas con puntillo"); b.arp (Down, A8d, 2).why ("El ritmo de corchea con puntillo del delay de The Edge."); add (b); }
{ ArpBuilder b (resoluciones, "Fusas");        b.arp (UpDown, A32, 3).gates ({ 0.6f }).why ("Fusas por tres octavas."); add (b); }

//==============================================================================
// SECUENCIADOR (100)
const char* bajos = "Bajos";
{ ArpBuilder b (bajos, "Bajo de Moroder");     b.seq (Forward, A16).notes ({ 0, 0, 0, 0, 0, 0, 0, 0, -2, -2, -2, -2, -1, -1, -1, -1 }).oct ({ -1, 0 }).gates ({ 0.5f }).vel ({ 115, 85 })
                                                .why ("Semicorcheas que saltan de octava, la línea de «I Feel Love» de Giorgio Moroder y Donna Summer."); add (b); }
{ ArpBuilder b (bajos, "Bajo de secuenciador new wave"); b.seq (Forward, A16).oct ({ -1, -1, 0, -1, -1, 0, -1, -1, 0, -1, -1, 0, -1, 0, -1, 0 }).gates ({ 0.45f })
                                                .why ("Semicorcheas con octavas en 3-3-3-3-2-2, como el bajo de «Blue Monday» de New Order."); add (b); }
{ ArpBuilder b (bajos, "Bajo de pop ochentero"); b.seq (Forward, A8).notes ({ 0, -3, -1, 0, -1, -3, -4, -3 }).oct ({ -1 }).gates ({ 0.6f })
                                                .why ("Una línea de corcheas que gira alrededor de la tónica, como el bajo de «Billie Jean» de Michael Jackson."); add (b); }
{ ArpBuilder b (bajos, "Bajo funk");           b.seq (Forward, A16).on ("x..x.xx.x.x..x.x").notes ({ 0, 0, 0, 7, 0, 6, 7, 0, 0, 0, 0, 4, 0, 0, 6, 7 }).oct ({ -1 }).gates ({ 0.35f }).swing (15)
                                                .why ("Síncopas y saltos a la octava, como el bajo de Bootsy Collins con James Brown."); add (b); }
{ ArpBuilder b (bajos, "Bajo de Motown");      b.seq (Forward, A8).on ("x.x.xxx.").notes ({ 0, 0, 4, 0, 5, 4, 2, 0 }).oct ({ -1 }).gates ({ 0.7f })
                                                .why ("Un bajo melódico y sincopado, como el de James Jamerson en los discos de Motown."); add (b); }
{ ArpBuilder b (bajos, "Bajo one drop");       b.seq (Forward, A8).on ("x.x...x.").notes ({ 0, 0, 2, 0, 0, 0, 4, 0 }).oct ({ -1 }).gates ({ 0.8f })
                                                .why ("El bajo con huecos del reggae «one drop», como Aston Barrett con Bob Marley."); add (b); }
{ ArpBuilder b (bajos, "Bajo de dub");         b.seq (Forward, A4).on ("x.xx").notes ({ 0, 0, -3, -2 }).oct ({ -1 }).gates ({ 0.9f })
                                                .why ("Notas largas y hondas con un silencio en el 2, como en el dub de King Tubby y Robbie Shakespeare."); add (b); }
{ ArpBuilder b (bajos, "Bajo en contratiempos de techno"); b.seq (Forward, A16).on ("..x...x...x...x.").oct ({ -1 }).gates ({ 0.5f })
                                                .why ("La tónica en el contratiempo de cada tiempo, el bajo que esquiva el bombo en el techno."); add (b); }
{ ArpBuilder b (bajos, "Bajo rodante de psytrance"); b.seq (Forward, A16).on (".xxx").oct ({ -1 }).gates ({ 0.3f }).vel ({ 1, 120, 90, 100 })
                                                .why ("Las tres semicorcheas tras el bombo del bajo de psytrance."); add (b); }
{ ArpBuilder b (bajos, "Bajo de reguetón");    b.seq (Forward, A16).on ("x..x..x.x..x..x.").notes ({ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, -1, 0, 0, -3, 0 }).oct ({ -1 }).gates ({ 0.6f })
                                                .why ("El bajo en el ritmo del dembow, que cambia de nota al final del compás."); add (b); }
{ ArpBuilder b (bajos, "Bajo de drum and bass"); b.seq (Forward, A2).notes ({ 0, -2, 3, 2 }).oct ({ -1 }).gates ({ 1.0f })
                                                .why ("Notas largas de blanca bajo un ritmo rápido, el bajo «reese» del drum and bass de Ed Rush y Noisia."); add (b); }
{ ArpBuilder b (bajos, "Bajo de garage");      b.seq (Forward, A16).on ("x..x..x...x.x...").notes ({ 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 4, 0, 2, 0, 0, 0 }).oct ({ -1 }).gates ({ 0.45f }).swing (25)
                                                .why ("Un bajo con swing y saltos cortos, como en el UK garage."); add (b); }
{ ArpBuilder b (bajos, "Bajo de disco");       b.seq (Forward, A8).notes ({ 0, 0, 0, 0, 3, 3, 4, 4 }).oct ({ -1, 0 }).gates ({ 0.45f })
                                                .why ("Las octavas en corcheas del bajo de disco (Chic, Bee Gees)."); add (b); }
{ ArpBuilder b (bajos, "Bajo de synthwave");   b.seq (Forward, A16).notes ({ 0, 0, 0, 0, 0, 0, 0, 0, -2, -2, -2, -2, -3, -3, -1, -1 }).oct ({ -1 }).gates ({ 0.6f }).vel ({ 120, 80, 95, 80 })
                                                .why ("Semicorcheas que empujan la tónica y bajan al final, el bajo del synthwave."); add (b); }
{ ArpBuilder b (bajos, "Bajo de house");       b.seq (Forward, A8).on (".x").notes ({ 0, 0, 0, 0, 0, 0, 3, 4 }).oct ({ -1 }).gates ({ 0.5f })
                                                .why ("El bajo en los contratiempos del house, que sube al final del compás."); add (b); }
{ ArpBuilder b (bajos, "Bajo de hip-hop");     b.seq (Forward, A16).on ("x.....x...x.....").notes ({ 0, 0, 0, 0, 0, 0, -1, 0, 0, 0, -3, 0, 0, 0, 0, 0 }).oct ({ -1 }).gates ({ 1.2f })
                                                .why ("Pocas notas largas que dejan sitio a la batería, como en el boom bap de los 90."); add (b); }

const char* melodias = "Secuencias melódicas";
{ ArpBuilder b (melodias, "Melodía en la escala"); b.seq (Forward, A16).notes ({ 0, 2, 4, 7, 4, 2, 0, -3 }).why ("Sube y baja por las notas del acorde de la escala."); add (b); }
{ ArpBuilder b (melodias, "Bajo caminante");   b.seq (Forward, A4).notes ({ 0, 2, 4, 5, 7, 5, 4, 2 }).gates ({ 0.9f }).oct ({ -1 }).why ("Un bajo de jazz que camina por la escala a negras."); add (b); }
{ ArpBuilder b (melodias, "Pregunta y respuesta"); b.seq (Forward, A8).on ("xxx.xx..xxx.x...").notes ({ 0, 2, 4, 0, 4, 2, 0, 0, 4, 5, 7, 0, 2, 0, 0, 0 }).why ("Una frase que pregunta y otra que contesta."); add (b); }
{ ArpBuilder b (melodias, "Motivo barroco");   b.seq (Forward, A16).notes ({ 0, 2, 4, 2, 0, 4, 7, 4, 5, 4, 2, 4, 0, -1, 0, 2 }).why ("Un motivo de semicorcheas a la manera de Vivaldi."); add (b); }
{ ArpBuilder b (melodias, "Ostinato oscuro");  b.seq (Forward, A8).notes ({ 0, 0, 2, 0, 3, 0, 2, -1 }).oct ({ -1 }).gates ({ 0.6f }).why ("Un ostinato grave que vuelve a la tónica."); add (b); }
{ ArpBuilder b (melodias, "Línea ácida");      b.seq (Forward, A16).notes ({ 0, 0, 7, 0, 2, 0, 9, 4 }).oct ({ -1, 0, -1, -1, 0, -1, -1, 0 })
                                                .gates ({ 0.4f, 1.6f, 0.4f, 0.4f, 1.6f, 0.4f, 0.4f, 1.6f }).vel ({ 127, 80, 110, 80, 127, 80, 110, 90 }).why ("Una línea de 303 con notas ligadas."); add (b); }
{ ArpBuilder b (melodias, "Campanas");         b.seq (Backward, A8).notes ({ 0, 4, 7, 9, 7, 4 }).oct ({ 1 }).gates ({ 2.0f }).vel ({ 110, 80, 95, 75, 90, 70 }).why ("Campanas que suenan hacia atrás y se dejan sonar."); add (b); }
{ ArpBuilder b (melodias, "Bajo sincopado");   b.seq (Forward, A16).on ("x..x..x...x.x...").notes ({ 0, 0, 0, 0, 0, 0, 4, 0, 0, 0, 3, 0, 2, 0, 0, 0 }).oct ({ -1 }).gates ({ 0.7f }).why ("Un bajo en la clave 3-2."); add (b); }
{ ArpBuilder b (melodias, "Ostinato de quince"); b.seq (Forward, A8).notes ({ 0, 3, 0, 4, 0, 5, 3, 0, 7, 0, 6, 0, 4, 5, 4 }).gates ({ 0.8f })
                                                .why ("Un ostinato de quince corcheas que se desplaza contra el compás, como el de «Tubular Bells» de Mike Oldfield."); add (b); }
{ ArpBuilder b (melodias, "Ostinato de terror"); b.seq (Forward, A8).notes ({ 7, 0, 0, 7, 0, 0, 7, 0, 7, 0 }).gates ({ 0.5f })
                                                .why ("Agudo-grave-grave en cinco por cuatro, como el piano de «Halloween» de John Carpenter."); add (b); }
{ ArpBuilder b (melodias, "Riff de sinte pop"); b.seq (Forward, A16).on ("x.x.x.xxx.x.x.x.").notes ({ 0, 0, 7, 0, 5, 0, 4, 2, 0, 0, 7, 0, 9, 0, 7, 0 }).gates ({ 0.5f })
                                                .why ("Un riff de semicorcheas con saltos, como los de los sintes del pop de los 80 (a-ha, Eurythmics)."); add (b); }
{ ArpBuilder b (melodias, "Frase de soul");    b.seq (Forward, A8).on ("xx.x.xx.").notes ({ 4, 2, 0, 2, 4, 4, 4, 0 }).gates ({ 0.8f }).swing (30)
                                                .why ("Una frase corta con swing como una respuesta de vientos del soul de Stax."); add (b); }
{ ArpBuilder b (melodias, "Contrapunto barroco"); b.seq (Forward, A16).notes ({ 0, 4, 2, 4, 0, 4, 2, 4, -1, 4, 2, 4, -1, 4, 2, 4 }).gates ({ 0.6f })
                                                .why ("Una nota que baja mientras otra se repite arriba, el contrapunto de una sola línea de Bach."); add (b); }
{ ArpBuilder b (melodias, "Riff de rock");     b.seq (Forward, A8).notes ({ 0, 0, 2, 0, 3, 0, 2, 0 }).oct ({ -1 }).gates ({ 0.6f })
                                                .why ("Un riff de guitarra en corcheas que vuelve a la tónica, como los de AC/DC."); add (b); }
{ ArpBuilder b (melodias, "Tema de western");  b.seq (Forward, A8).on ("xx.xx.x.").notes ({ 0, 3, 0, 3, 0, 0, -1, 0 }).gates ({ 0.7f })
                                                .why ("Un tema de dos notas que se responde, como en los westerns de Ennio Morricone."); add (b); }
{ ArpBuilder b (melodias, "Cajita de música"); b.seq (Forward, A8).notes ({ 0, 2, 4, 7, 4, 2, 4, 0 }).oct ({ 1 }).gates ({ 1.5f }).vel ({ 90, 70, 80, 75 })
                                                .why ("Una melodía aguda que se deja sonar, como una cajita de música."); add (b); }
{ ArpBuilder b (melodias, "Melodía de vals");  b.seq (Forward, A4).notes ({ 0, 4, 4, 2, 4, 4 }).vel ({ 110, 70, 70 }).gates ({ 0.8f })
                                                .why ("Un, dos, tres: el bajo y los acordes del vals en una sola línea."); add (b); }
{ ArpBuilder b (melodias, "Giga celta");       b.seq (Forward, A8T).notes ({ 0, 2, 4, 2, 0, -1, 0, 2, 4, 5, 4, 2 }).gates ({ 0.7f }).vel ({ 115, 80, 90 })
                                                .why ("Una giga en tresillos, como las melodías de violín y flauta irlandesas."); add (b); }

const char* berlin = "Escuela de Berlín";
{ ArpBuilder b (berlin, "Secuencia hipnótica"); b.seq (Forward, A16).notes ({ 0, 2, 4, 7, 4, 2 }).oct ({ 0, 0, 0, 0, 1, 0, 0, 0 }).gates ({ 0.5f })
                                                .why ("Seis notas contra ocho octavas: la secuencia se desplaza como en «Phaedra» de Tangerine Dream."); add (b); }
{ ArpBuilder b (berlin, "Secuencia en espiral"); b.seq (Forward, A8).notes ({ 0, 4, 2, 4 }).gates ({ 0.8f }).vel ({ 110, 80, 95, 80 })
                                                .why ("Una espiral de corcheas, como las secuencias de «Oxygène» de Jean-Michel Jarre."); add (b); }
{ ArpBuilder b (berlin, "Octavas que caminan"); b.seq (Forward, A16).notes ({ 0, 0, 7, 0, 4, 0, 2, 0 }).oct ({ 0, -1 }).gates ({ 0.5f })
                                                .why ("Una nota grave que vuelve entre las demás, como en los secuenciadores de Klaus Schulze."); add (b); }
{ ArpBuilder b (berlin, "Secuencia de siete"); b.seq (Forward, A16).notes ({ 0, 2, 0, 4, 0, 5, 4 }).gates ({ 0.5f }).vel ({ 115, 80, 90 })
                                                .why ("Siete notas con acentos de tres, para que nunca caiga igual."); add (b); }
{ ArpBuilder b (berlin, "Secuencia que se desplaza"); b.seq (Forward, A16).on ("xxxxxxxxxxxxx").notes ({ 0, 2, 4, 2, 7, 4, 2, 4, 0, -1, 0, 2, 4 }).gates ({ 0.45f })
                                                .why ("Trece pasos sobre un compás de dieciséis: la frase avanza un poco cada vez."); add (b); }
{ ArpBuilder b (berlin, "Secuencia cósmica");  b.seq (Forward, A16).notes ({ 0, 4, 7, 9, 7, 4 }).oct ({ 0, 0, 1, 0 }).gates ({ 0.7f }).vel ({ 105, 80, 95, 75 })
                                                .why ("Notas abiertas y octavas, el sonido cósmico de la música electrónica alemana de los 70."); add (b); }
{ ArpBuilder b (berlin, "Secuencia de quintas"); b.seq (Forward, A16).notes ({ 0, 4, 0, 4, 1, 5, 1, 5 }).gates ({ 0.5f })
                                                .why ("Quintas que suben por la escala, como en las secuencias de «Equinoxe» de Jarre."); add (b); }
{ ArpBuilder b (berlin, "Secuencia con acentos"); b.seq (Forward, A16).notes ({ 0, 2, 4, 2 }).vel ({ 127, 60, 80, 60, 100, 60, 80, 60, 110, 60, 80, 60, 90, 60, 80, 60 }).gates ({ 0.5f })
                                                .why ("Cuatro notas con acentos que cambian a lo largo del compás, como un filtro de envolvente."); add (b); }
{ ArpBuilder b (berlin, "Secuencia descendente"); b.seq (Forward, A16).notes ({ 7, 6, 4, 3, 2, 0, -1, 0 }).gates ({ 0.5f })
                                                .why ("Una secuencia que cae por la escala y vuelve a empezar."); add (b); }
{ ArpBuilder b (berlin, "Secuencia de pedal"); b.seq (Forward, A16).notes ({ 0, 4, 0, 5, 0, 7, 0, 5 }).oct ({ -1, 0, -1, 0, -1, 0, -1, 0 }).gates ({ 0.5f })
                                                .why ("Una nota grave fija entre las de arriba, el pedal de las secuencias de Vangelis."); add (b); }

const char* techno = "Techno y acid";
{ ArpBuilder b (techno, "Acid de Chicago");    b.seq (Forward, A16).notes ({ 0, 0, 7, 0, 0, 3, 0, 5 }).oct ({ -1, 0, -1, -1, 0, -1, -1, 0 }).gates ({ 0.4f, 0.4f, 1.6f, 0.4f, 0.4f, 1.6f, 0.4f, 0.4f })
                                                .vel ({ 127, 80, 110, 80, 90, 127, 80, 100 }).why ("Una línea de TB-303 con notas ligadas y acentos, como en «Acid Tracks» de Phuture."); add (b); }
{ ArpBuilder b (techno, "Acid largo");         b.seq (Forward, A16).notes ({ 0, 0, 3, 0, 7, 0, 5, 3, 0, 0, 2, 0, 9, 7, 5, 3 }).oct ({ -1, -1, 0, -1, 0, -1, 0, 0, -1, -1, 0, -1, 0, 0, 0, 0 })
                                                .gates ({ 0.4f, 0.4f, 1.5f, 0.4f }).vel ({ 120, 80, 100, 80, 127, 80, 100, 90 }).why ("Un compás entero de 303, como en el acid techno de Hardfloor."); add (b); }
{ ArpBuilder b (techno, "Golpes de dub techno"); b.seq (Forward, A8).on ("..x...x.").notes ({ 0, 0, 0, 0, 0, 0, 2, 0 }).gates ({ 1.5f })
                                                .why ("Un golpe largo en los contratiempos para dejarlo en el eco, como en Basic Channel."); add (b); }
{ ArpBuilder b (techno, "Techno de Detroit");  b.seq (Forward, A16).notes ({ 0, 2, 4, 2, 0, 4, 5, 4 }).gates ({ 0.6f }).vel ({ 115, 85 })
                                                .why ("Una figura melódica y optimista, como en el techno de Detroit de Derrick May."); add (b); }
{ ArpBuilder b (techno, "Hipnosis minimal");   b.seq (Forward, A16).on ("x..x..x..x..x...").gates ({ 0.3f }).vel ({ 120, 90, 100, 90, 110 })
                                                .why ("Una sola nota en un ritmo de tres que gira, como en el minimal de Richie Hawtin."); add (b); }
{ ArpBuilder b (techno, "Gotas de minimal");   b.seq (Forward, A16).on ("x.x..x.x").notes ({ 0, 0, 1, 0, 0, 2, 0, 1 }).gates ({ 0.25f })
                                                .why ("Notas muy cortas con pocos cambios, como los sonidos de Plastikman."); add (b); }
{ ArpBuilder b (techno, "Ácido descendente");  b.seq (Forward, A16).notes ({ 7, 6, 4, 3, 2, 0, -1, 0 }).oct ({ 0, -1 }).gates ({ 0.4f, 1.4f }).why ("Una 303 que cae por la escala saltando de octava."); add (b); }
{ ArpBuilder b (techno, "Pulso de EBM");       b.seq (Forward, A16).oct ({ -1, -1, 0, -1 }).gates ({ 0.4f }).vel ({ 127, 80, 100, 80 })
                                                .why ("Semicorcheas machaconas con octavas, como en el EBM de Nitzer Ebb y DAF."); add (b); }
{ ArpBuilder b (techno, "Bleeps de Sheffield"); b.seq (Forward, A8).notes ({ 7, 7, 4, 7 }).oct ({ 1 }).gates ({ 0.2f })
                                                .why ("Pitidos cortos y agudos, el «bleep techno» de LFO y Sweet Exorcist."); add (b); }
{ ArpBuilder b (techno, "Techno industrial");  b.seq (Forward, A16).on ("x.xxx.xx").notes ({ 0, 0, -1, 0, 0, 0, 1, 0 }).oct ({ -1 }).gates ({ 0.35f })
                                                .why ("Un bajo duro y repetitivo para techno de almacén."); add (b); }

const char* minimal = "Minimalismo";
{ ArpBuilder b (minimal, "Pulso de negras");   b.seq (Forward, A4).gates ({ 0.5f }).why ("Una nota en cada negra."); add (b); }
{ ArpBuilder b (minimal, "Dos notas");         b.seq (Forward, A2).notes ({ 0, 4 }).gates ({ 0.9f }).why ("Dos notas largas que se alternan."); add (b); }
{ ArpBuilder b (minimal, "Fase");              b.seq (Forward, A16).on ("xxxxx.xxxxx").notes ({ 0, 2, 4, 0, 2, 4, 5, 2, 4, 0, 2, 4 }).why ("Ritmo de 11 contra notas de 12: el desfase de Steve Reich."); add (b); }
{ ArpBuilder b (minimal, "Fase de piano");     b.seq (Forward, A16).notes ({ 0, 1, 4, 5, 6, 1, 0, 5, 4, 1, 6, 5 }).gates ({ 0.6f })
                                                .why ("Las doce notas de «Piano Phase» de Steve Reich, llevadas a tu escala."); add (b); }
{ ArpBuilder b (minimal, "Pulsos de dieciocho"); b.seq (Forward, A8).notes ({ 0, 0, 0, 0, 2, 2, 2, 2 }).vel ({ 127, 90, 70, 90 }).gates ({ 0.6f })
                                                .why ("Corcheas que crecen y menguan, los pulsos de «Music for 18 Musicians» de Reich."); add (b); }
{ ArpBuilder b (minimal, "Pulso de In C");     b.seq (Forward, A8).oct ({ 1 }).gates ({ 0.4f })
                                                .why ("La nota aguda que marca las corcheas en «In C» de Terry Riley."); add (b); }
{ ArpBuilder b (minimal, "Figura en tresillos"); b.seq (Forward, A8T).notes ({ 0, 2, 4, 2, 0, 2 }).gates ({ 0.8f })
                                                .why ("Una figura de tres notas en tresillos que se repite, como en Philip Glass."); add (b); }
{ ArpBuilder b (minimal, "Tintinnabuli");      b.seq (Forward, A4).notes ({ 0, 1, 2, 1, 0, -1, 0, 2 }).gates ({ 1.8f }).vel ({ 80, 70 })
                                                .why ("Notas lentas por grados vecinos, como en «Spiegel im Spiegel» de Arvo Pärt."); add (b); }
{ ArpBuilder b (minimal, "Música para aeropuertos"); b.seq (Forward, A2).notes ({ 0, 4, 2, 5, 4 }).chance ({ 1.0f, 0.7f, 0.8f, 0.6f, 0.9f }).gates ({ 2.0f }).vel ({ 80, 70 })
                                                .why ("Notas largas que a veces no suenan y se superponen, como en «Music for Airports» de Brian Eno."); add (b); }

const char* mundo = "Latino y del mundo";
{ ArpBuilder b (mundo, "Montuno de piano");    b.seq (Forward, A8).on ("x.xx.xx.x.xx.xx.").notes ({ 0, 0, 2, 4, 0, 2, 4, 2, 0, 0, 2, 4, 0, 2, 5, 4 }).oct ({ 0, 1 }).gates ({ 0.5f })
                                                .why ("El montuno sincopado del piano de salsa, como el de Eddie Palmieri."); add (b); }
{ ArpBuilder b (mundo, "Guajeo de tres");      b.seq (Forward, A8).on ("x.x.xx.x").notes ({ 4, 2, 0, 2, 4, 5, 4, 2 }).gates ({ 0.5f })
                                                .why ("El guajeo del tres cubano en el son."); add (b); }
{ ArpBuilder b (mundo, "Línea de bossa nova"); b.seq (Forward, A16).on ("x..x..x...x..x..").notes ({ 0, 0, 0, 4, 0, 0, 2, 0, 0, 0, 4, 0, 0, 5, 0, 0 }).gates ({ 0.6f })
                                                .why ("Notas en la clave de la bossa nova de Jobim."); add (b); }
{ ArpBuilder b (mundo, "Guitarra de highlife"); b.seq (Forward, A16).notes ({ 4, 2, 4, 7, 4, 2, 0, 2 }).gates ({ 0.4f })
                                                .why ("Las guitarras brillantes y entrelazadas del highlife de Ghana."); add (b); }
{ ArpBuilder b (mundo, "Afrobeat entrelazado"); b.seq (Forward, A16).on ("x.x.xx.x").notes ({ 0, 0, 2, 0, 4, 2, 0, 0 }).gates ({ 0.3f })
                                                .why ("Una figura corta que encaja con otras, como las guitarras de Fela Kuti."); add (b); }
{ ArpBuilder b (mundo, "Cadencia andaluza");   b.seq (Forward, A4).notes ({ 0, -1, -2, -3 }).gates ({ 1.0f })
                                                .why ("Cuatro notas que bajan por la escala, la cadencia del flamenco (mejor en frigio)."); add (b); }
{ ArpBuilder b (mundo, "Acordeón de cumbia");  b.seq (Forward, A16).notes ({ 4, 5, 4, 2, 0, 2, 4, 4, 4, 5, 7, 5, 4, 2, 0, 0 }).gates ({ 0.6f })
                                                .why ("Una melodía de acordeón de cumbia que va y viene por la escala."); add (b); }
{ ArpBuilder b (mundo, "Kotekan de gamelan");  b.seq (Forward, A16).notes ({ 0, 1, 0, 2, 1, 0, 1, 2 }).gates ({ 0.5f })
                                                .why ("Las figuras entrelazadas del gamelán de Bali (mejor en una escala pentatónica)."); add (b); }
{ ArpBuilder b (mundo, "Arpa llanera");        b.seq (Forward, A16T).notes ({ 0, 2, 4, 7, 4, 2 }).gates ({ 0.7f }).vel ({ 115, 85, 95 })
                                                .why ("El arpa del joropo venezolano y colombiano, en tresillos."); add (b); }
{ ArpBuilder b (mundo, "Mbira");               b.seq (Forward, A16).notes ({ 0, 4, 2, 4, 1, 4, 2, 4 }).gates ({ 0.8f })
                                                .why ("Una nota que se repite arriba mientras abajo cambia, como en la mbira de Zimbabue."); add (b); }

const char* chipSeq = "Chiptune y videojuegos";
{ ArpBuilder b (chipSeq, "Melodía de plataformas"); b.seq (Forward, A16).on ("x.xx.x.xx.x.xxx.").notes ({ 0, 0, 4, 7, 0, 4, 0, 9, 7, 0, 4, 0, 2, 4, 2, 0 }).gates ({ 0.5f })
                                                .why ("Una melodía saltarina de juego de plataformas de 8 bits."); add (b); }
{ ArpBuilder b (chipSeq, "Bajo de chiptune");  b.seq (Forward, A8).notes ({ 0, 0, 3, 3, 4, 4, 3, 3 }).oct ({ -1, 0 }).gates ({ 0.5f })
                                                .why ("El bajo de octavas del canal triangular de la NES."); add (b); }
{ ArpBuilder b (chipSeq, "Tema de castillo");  b.seq (Forward, A8).notes ({ 0, 1, 2, 1, 0, -1, 0, -2 }).gates ({ 0.6f })
                                                .why ("Una melodía por grados vecinos que suena a castillo (mejor en menor)."); add (b); }
{ ArpBuilder b (chipSeq, "Fanfarria de victoria"); b.seq (Forward, A8T).notes ({ 0, 0, 0, 2, 4, 7 }).gates ({ 0.6f, 0.6f, 0.6f, 0.6f, 0.6f, 1.8f })
                                                .why ("La fanfarria de tres notas repetidas y subida al ganar."); add (b); }
{ ArpBuilder b (chipSeq, "Música de tienda");  b.seq (Forward, A8).notes ({ 0, 2, 4, 2, 5, 4, 2, 0 }).swing (50).gates ({ 0.6f })
                                                .why ("Una melodía tranquila con swing, la de las tiendas de los juegos de rol."); add (b); }
{ ArpBuilder b (chipSeq, "Pitido de aventura"); b.seq (Forward, A16).notes ({ 7, 4, 7, 9, 7, 4 }).oct ({ 1 }).gates ({ 0.3f })
                                                .why ("Una figura aguda y corta que anima a seguir explorando."); add (b); }
{ ArpBuilder b (chipSeq, "Persecución de 8 bits"); b.seq (Forward, A16).notes ({ 0, 1, 0, 3, 0, 1, 0, 4 }).gates ({ 0.4f })
                                                .why ("Una figura rápida que vuelve siempre a la tónica, la de las persecuciones."); add (b); }
{ ArpBuilder b (chipSeq, "Nana de 8 bits");    b.seq (Forward, A8).notes ({ 4, 2, 0, 2, 4, 4, 4 }).gates ({ 0.9f }).vel ({ 90, 75 })
                                                .why ("Una melodía sencilla y dulce de pantalla de descanso."); add (b); }

const char* repetidas = "Notas repetidas";
{ ArpBuilder b (repetidas, "Repetición en semicorcheas"); b.seq (Forward, A16).vel ({ 127, 70, 90, 70 }).gates ({ 0.4f }).why ("La misma nota en semicorcheas con acentos."); add (b); }
{ ArpBuilder b (repetidas, "Trémolo");         b.seq (Forward, A32).vel ({ 110, 60 }).gates ({ 0.5f }).why ("La nota repetida en fusas, el trémolo de las cuerdas."); add (b); }
{ ArpBuilder b (repetidas, "Martillo de octavas"); b.seq (Forward, A16).oct ({ 0, 1 }).vel ({ 120, 90 }).gates ({ 0.35f }).why ("La nota y su octava alternadas."); add (b); }
{ ArpBuilder b (repetidas, "Galope de western"); b.seq (Forward, A16).on ("x.xx").vel ({ 120, 1, 80, 95 }).gates ({ 0.4f })
                                                .why ("El galope de la caballería de Rossini que repetían los westerns."); add (b); }
{ ArpBuilder b (repetidas, "Cuerdas barrocas"); b.seq (Forward, A16).notes ({ 0, 0, 0, 0, 2, 2, 2, 2, 4, 4, 4, 4, 2, 2, 2, 2 }).vel ({ 120, 80, 100, 80 }).gates ({ 0.5f })
                                                .why ("Notas repetidas en grupos de cuatro que cambian, como en «El invierno» de Vivaldi."); add (b); }
{ ArpBuilder b (repetidas, "Redoble de nota"); b.seq (Forward, A32).vel ({ 40, 46, 52, 58, 64, 70, 76, 82, 88, 94, 100, 106, 112, 118, 124, 127 }).gates ({ 0.3f })
                                                .why ("La nota en fusas creciendo como un redoble."); add (b); }
{ ArpBuilder b (repetidas, "Corcheas con acento"); b.seq (Forward, A8).vel ({ 127, 60, 90, 60, 110, 60, 90, 60 }).gates ({ 0.6f })
                                                .why ("Corcheas de una sola nota con acentos que dibujan el compás."); add (b); }

const char* movimiento = "Movimiento y variación";
{ ArpBuilder b (movimiento, "Péndulo");        b.seq (Pendulum, A16).notes ({ 0, 1, 2, 3, 4, 5, 6, 7 }).why ("La escala arriba y abajo sin parar."); add (b); }
{ ArpBuilder b (movimiento, "Paseo al azar");  b.seq (RandomDir, A16T).notes ({ 0, 2, 4, 7, 9, 11 }).gates ({ 0.6f }).why ("Notas del acorde en orden al azar, en tresillos."); add (b); }
{ ArpBuilder b (movimiento, "Respuesta en eco"); b.seq (Forward, A16d).notes ({ 0, 0, 0, 4, 4, 4, 2, 2 }).vel ({ 120, 75, 45, 120, 75, 45, 110, 60 }).why ("Cada nota y sus ecos cada vez más suaves."); add (b); }
{ ArpBuilder b (movimiento, "Secuencia generativa"); b.seq (RandomDir, A16).notes ({ 0, 2, 4, 5, 7, 9 }).chance ({ 0.8f }).gates ({ 0.5f })
                                                .why ("Notas al azar y silencios al azar: una secuencia que se inventa sola, como en los modulares."); add (b); }
{ ArpBuilder b (movimiento, "Péndulo de terceras"); b.seq (Pendulum, A8).notes ({ 0, 2, 4, 6, 8 }).gates ({ 0.7f }).why ("Por terceras arriba y abajo, un acorde que se despliega."); add (b); }
{ ArpBuilder b (movimiento, "Secuencia con probabilidad"); b.seq (Forward, A16).notes ({ 0, 4, 2, 7, 0, 5, 4, 2 }).chance ({ 1.0f, 0.5f, 0.75f, 0.5f }).gates ({ 0.5f })
                                                .why ("Una frase en la que algunas notas sólo suenan a veces."); add (b); }
{ ArpBuilder b (movimiento, "Escala hacia atrás"); b.seq (Backward, A16).notes ({ 0, 1, 2, 3, 4, 5, 6, 7 }).gates ({ 0.5f }).why ("La escala de arriba abajo."); add (b); }

const char* complejos = "Complejos";
{ ArpBuilder b (complejos, "Frase larga");     b.seq (Forward, A16).on ("xxx.xx.xxx.x.xx.")
                                                .notes ({ 0, 2, 4, 4, 5, 4, 2, 7, 6, 4, 4, 2, 0, -1, 0, 0 }).oct ({ 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 })
                                                .vel ({ 120, 80, 100, 1, 110, 75, 1, 120, 90, 100, 1, 85, 1, 70, 115, 1 }).gates ({ 0.5f, 0.3f, 0.8f, 0.5f, 1.2f, 0.3f, 0.5f, 0.9f }).why ("Una frase de un compás con su ritmo y sus acentos."); add (b); }

const char* hiphop = "Hip-hop y R&B";
{ ArpBuilder b (hiphop, "Melodía con swing de Dilla"); b.seq (Forward, A16).on ("x..x.x..x.x..x..").notes ({ 4, 0, 0, 2, 0, 0, 0, 0, 4, 0, 5, 0, 0, 2, 0, 0 }).swing (60).gates ({ 0.7f })
                                                .why ("Notas con un swing suelto y atrasado, como en los beats de J Dilla."); add (b); }
{ ArpBuilder b (hiphop, "Plucks de trap");     b.seq (Forward, A16T).on ("x.x.xx").notes ({ 0, 0, 7, 0, 4, 2 }).gates ({ 0.4f })
                                                .why ("Plucks en tresillos de semicorchea como las melodías del trap de Metro Boomin."); add (b); }
{ ArpBuilder b (hiphop, "Neo-soul");           b.seq (Forward, A8).notes ({ 0, 2, 4, 6, 4, 2 }).gates ({ 1.2f }).swing (40).vel ({ 95, 75 })
                                                .why ("Notas ligadas con séptima y swing, como en el neo-soul de D'Angelo y Erykah Badu."); add (b); }
{ ArpBuilder b (hiphop, "Campanas de drill");  b.seq (Forward, A16).on ("x..x..x...x..x..").notes ({ 7, 0, 0, 4, 0, 0, 5, 0, 0, 0, 4, 0, 0, 2, 0, 0 }).gates ({ 0.6f })
                                                .why ("Las melodías de campana oscuras del drill de Londres."); add (b); }
