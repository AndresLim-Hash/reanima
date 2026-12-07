# 100 presets nuevos alrededor de STEP FX (07-12-2026)

Pedido: 50 presets nuevos de STEP FX y 50 presets generales que aprovechen de verdad los efectos nuevos de STEP FX.
No se ha quitado ni cambiado ningún preset existente: STEP FX pasa de 200 a 250 presets y el banco general de 300 a 350.

## Cómo están hechos

- **Los 50 de STEP FX** (`Source/PatternPresetsFx2.inc`) usan los diez efectos nuevos (Paso banda, Muesca, Pico, Peine, Anillo, Bitcrusher, Downsampler, Chorus, Flanger y Excitador), solos o con los de antes. Cada uno sigue un caso real: un sonido de una escena o de un artista, dicho en su descripción (se ve al pasar el ratón por el menú). Como los 200, ninguno usa Distorsión.
- **Los 50 generales** (`research/presets/banco_stepfx.py` → `Source/FactoryBank5.inc`) traen cada uno uno de esos 50 patrones, y cada patrón sale en un solo preset general. El sonido está pensado para el patrón: el bajo para el wobble, el tambor para el 3-3-2, el drone para el peine afinado... Usan los seis motores (A 20, C 16, D 6, E 4, F 3, B 1), envolventes, filtro, TIMBRE (Brillo, Arco, Apagado, Mecanismo), LFO, MACROS, MATRIZ, FX y WARP; 9 traen además un patrón de ARP · SEQ. Sin saturación: el crujido lo ponen Bitcrusher y Downsampler en STEP FX.
- **Niveles**: tres pasadas con `nivelar250.py` sobre cuatro samples (cello, pluck, voz y piano). Al final, ninguno está a más de 1 dB de su objetivo (−24,5 LUFS, o −1,5 dBTP de pico si el pico manda).

## Los 50 de STEP FX


### Filtros de banda y pico

| Preset | Inspiración y uso |
|---|---|
| Wah de funk | El wah de las guitarras de disco (Nile Rodgers y Chic): un pico resonante que sube en cada tiempo. Para teclas, guitarras y acordes picados. |
| Talkbox de G-funk | La vocal que habla del talkbox de Roger Troutman y los leads del G-funk de Dr. Dre: un paso banda que salta entre formantes a corcheas. |
| Banda ácida | La línea de 303 del acid techno de hoy (Charlotte de Witte, Amelie Lens): una banda estrecha que dibuja la frase y acentos de volumen. |
| Formantes a negras | Un filtro de banda que dice «a-e-o-i» a negras, como los vocoders y filtros de vocal del filter house francés. |
| Teléfono en el cuarto tiempo | El efecto de radio o teléfono que estrecha una voz al final de la frase, como en las intros de hip-hop de Kanye West: banda estrecha sólo en el último tiempo de cada compás. |
| Wobble en tresillos | El wobble de dubstep y riddim (Skrillex, Excision) en corcheas de tresillo: una banda que va y viene sobre un bajo sostenido. |
| Reese que habla | El bajo reese de drum & bass (Noisia, Sub Focus): un pico que se pasea por los medios y una muesca lenta que lo vacía. |
| Barrido de muesca | Un hueco estrecho que recorre el sonido de grave a agudo en dos compases, como el phaser lento de los pads de Jon Hopkins. |
| Muesca en tresillos | Un hueco que salta en tresillos de negra, el balanceo de tres del afro house de Keinemusik sobre un pad o una percusión larga. |
| Pico de log drum | El golpe de madera del log drum del amapiano (Kabza De Small, DJ Maphorisa): un pico grave en la síncopa del bajo. |

### Peine y anillo

| Preset | Inspiración y uso |
|---|---|
| Peine en Do menor | Un filtro en peine que hace «cantar» cualquier sonido las notas de un acorde de Do menor, como las texturas resonantes de Amon Tobin y Arca. |
| Peine de quintas | Un peine que alterna Do y Sol a negras con envíos a la reverb: el zumbido afinado de los pianos y ruidos procesados de Jon Hopkins. |
| Campanitas de Karplus | Golpes metálicos afinados sobre la percusión, como los plucks de Four Tet: el peine sólo en algunas semicorcheas, muy agudo. |
| Peine que sube | Una subida para antes del drop: el peine sube por semitonos durante dos compases, como los risers afinados del EDM de festival. |
| Peine dub | El dub techno de Basic Channel: un peine grave en Do y Sol, y ecos que se escapan en el contratiempo. |
| Arpa de peine | Un arpegio de Do mayor séptima tocado por el peine sobre un pad o un ruido, como los ambientes de Brian Eno y Tycho. |
| Voz de robot | La voz metálica de los robots de la ciencia ficción y del electro de Kraftwerk: modulación en anillo grave que cambia a corcheas. |
| Campanas de anillo | Golpes de campana inarmónica en algunos pasos, con cola de reverb, como las texturas de Aphex Twin y el IDM. |
| Anillo industrial | El metal del techno industrial (Surgeon, Ancient Methods): anillo en los contratiempos y una puerta seca. |
| Aleteo metálico | Un anillo muy grave que hace aletear el sonido como un trémolo áspero, como los pads rotos de Oneohtrix Point Never. |

### Lo-fi y digital

| Preset | Inspiración y uso |
|---|---|
| Crujido de trap | El crujido digital del rage y el trap actual (Playboi Carti, Travis Scott): menos bits en algunos golpes del compás. |
| Sampler de 12 bits | El grano del sampler de 12 bits del boom bap (J Dilla, Pete Rock): menos bits y menos muestreo todo el rato, suave. |
| Consola de 8 bits | El sonido de consola del chiptune y el hyperpop (Anamanaguchi, 100 gecs): el sonido se rompe en 6 bits y baja de muestreo a corcheas. |
| Glitch de datos | Los errores digitales del IDM de Autechre y el glitch: la frecuencia de muestreo salta a fusas en ráfagas cortas. |
| Hyperpop roto | El hyperpop de SOPHIE y A.G. Cook: un sonido brillante que se rompe en bits y salta una octava arriba. |
| Transmisión | Una radio lejana: banda estrecha y bits que vienen y van, como las voces de interludio del R&B alternativo y el lo-fi. |
| Muestreo que cae | Una transición: en dos compases el muestreo baja hasta quedarse en ruido de aliasing, como un tema que se «pixela» antes del corte. |
| Casete gastado | Una cinta gastada: chorus lento que la desafina, agudos apagados y algo de grano, como el lo-fi de Mac DeMarco y los beats de estudio. |
| Bitcrush en contratiempo | El stab de tech house que cruje en el contratiempo (Chris Lake, Fisher): menos bits en cada corchea débil. |
| Aliasing de jungle | El grano de los samplers de los 90 en el jungle (Goldie, LTJ Bukem): el muestreo baja en el patrón de breakbeat. |

### Chorus, flanger y brillo

| Preset | Inspiración y uso |
|---|---|
| Flanger de jet | El flanger de avión del French house (Stardust, Thomas Bangalter): una pasada cada medio compás, que entra y sale. |
| Flanger en contratiempo | El charles con flanger del tech house: el flanger sólo en las corcheas débiles. |
| Chorus que respira | Un chorus que se abre y se cierra a negras, como los pads del synthwave (The Midnight, FM-84). |
| Coro cada cuatro compases | Un ensanche que llega en el último compás de cada cuatro, como el estribillo que se abre en el pop electrónico. |
| Brillo en los tiempos | Armónicos agudos sólo en los tiempos fuertes, como el empuje de las baterías y acordes del pop de radio (Max Martin). |
| Brillo de shaker | El brillo de los shakers del amapiano: excitador en las semicorcheas débiles y una puerta corta. |
| Flanger de reese | El reese de neurofunk y drum & bass (Pendulum, Netsky): flanger en los golpes del bajo y un hueco que se mueve. |
| Chorus de dream pop | Las guitarras con chorus del dream pop de Beach House y DIIV: chorus profundo y un vaivén lento entre los lados. |

### Urbano y club con FX

| Preset | Inspiración y uso |
|---|---|
| Dembow con peine | El dembow dominicano (El Alfa, Rochy RD): la puerta de volumen en el ritmo de la caja y el peine que afina cada golpe. |
| Perreo filtrado | La intro filtrada del reggaetón de Tainy y Bad Bunny: paso banda en el ritmo del dembow, que se abre en el último compás. |
| Tamborzão de anillo | El tamborzão del funk carioca (DJ Marlboro, Kevin o Chris): el anillo metálico en el 3-3-2 y una puerta seca. |
| Funk automotivo | El funk automotivo y el mandelão de São Paulo: golpes de pocos bits y bajada de muestreo, crudos y repetitivos. |
| Garage de muesca | El 2-step del UK garage (MJ Cole, Sammy Virji): una muesca que se balancea con swing y el sonido que se agacha con el bombo partido. |
| Grime de 8 bits | El eskibeat de Wiley y el grime de 140: notas staccato de pocos bits en un ritmo cortado. |
| Stutter de tech house | El build del tech house de Fisher y Chris Lake: el último tiempo tartamudea a fusas y el flanger entra en el cuarto compás. |
| Rollo de drum & bass | El rollo de drum & bass a 174 (Sub Focus, Chase & Status): la puerta en el patrón de dos pasos y una banda que barre. |
| Log drum con pico | La línea de log drum del amapiano (Kabza De Small, Uncle Waffles): un pico grave que golpea la síncopa y brillo en los shakers. |
| Hard techno de anillo | El hard techno y el schranz (Sara Landry, I Hate Models): anillo y bajada de muestreo en los contratiempos a toda velocidad. |
| Jersey club con flanger | El rebote del jersey club (DJ Sliink, Bandmanrill): la puerta en el ritmo del bombo y un flanger que barre cada compás. |
| Afro house de peine | El afro house tribal de &ME y Black Coffee: un peine afinado en el 3-3-2 y una muesca que gira despacio. |

## Los 50 generales


### STEP FX · Bajos

| Preset | Motor | STEP FX | ARP · SEQ | Qué es | Para qué |
|---|---|---|---|---|---|
| Reese que habla | C | Reese que habla | — | Un reese de dos voces desafinadas, grave y ancho en los medios, al que un pico resonante hace hablar y una muesca lenta vacía por dentro: el bajo de drum & bass de Noisia y Sub Focus. | Drum & bass, neurofunk, bass music a 170-175 BPM. Notas largas en la octava grave. |
| Wobble de riddim | C | Wobble en tresillos | — | Un bajo de sierra resintetizado y mono, con una banda que va y viene en corcheas de tresillo: el wobble del dubstep y el riddim de Excision. Macro 1 abre el filtro. | Dubstep, riddim, bass house. Una nota sostenida por compás. |
| Sub de log drum | A | Pico de log drum | — | Un golpe grave y redondo que cae de tono, como un tambor de madera afinado, con un pico que lo hace sonar a log drum en la síncopa: el bajo del amapiano de Kabza De Small. | Amapiano, afro house, private school piano. Notas cortas y graves. |
| Bajo automotivo | C | Funk automotivo | — | Un sub grave que cae de tono, golpeado en el patrón del funk y crujiente por el Bitcrusher de STEP FX: el bajo del funk automotivo y del mandelão de São Paulo. | Funk automotivo, mandelão, phonk brasileño. Notas graves que repiten. |
| Bajo de garage con muesca | A | Garage de muesca | Bajo de garage | Un bajo mono que se desliza y abre el filtro en cada nota, con una muesca que se balancea con el swing: el bajo de UK garage de MJ Cole y el revival de Sammy Virji. | UK garage, 2-step, bassline. Líneas de bajo de corcheas. |
| Bajo ácido de banda | C | Banda ácida | Línea ácida | Un bajo de pocos armónicos, mono y resbaladizo, tocando una línea ácida mientras una banda estrecha dibuja la frase: el acid techno de hoy, de Charlotte de Witte a Amelie Lens. | Acid techno, acid house, rave. Toca una nota: la secuencia hace la línea. |
| Rumble de hard techno | A | Hard techno de anillo | — | Un bajo grave y sucio de tu sample, picado y con cola de sala, al que el anillo y el muestreo roto dan el metal de los contratiempos: el rumble del hard techno de Sara Landry e I Hate Models. | Hard techno, schranz, industrial a 145-155 BPM. Una nota grave por compás. |
| Sub dub con peine | D | Peine dub | — | Un sub largo y profundo que el peine afina en Do y Sol, con ecos que se escapan: el bajo del dub techno de Basic Channel y Deepchord. | Dub techno, deep techno, minimal. Notas largas. |
| Neuro con flanger | C | Flanger de reese | — | Un reese que brilla con unísono ancho y un flanger que barre los golpes del bajo: el neurofunk de Pendulum y Netsky. Macro 1 abre el filtro. | Neurofunk, drum & bass. Notas cortas en el ritmo. |

### STEP FX · Leads y plucks

| Preset | Motor | STEP FX | ARP · SEQ | Qué es | Para qué |
|---|---|---|---|---|---|
| Lead de G-funk | C | Talkbox de G-funk | — | Un lead de sinte agudo y mono que se desliza entre notas con vibrato, y un paso banda que lo hace hablar como un talkbox: los leads del G-funk de Dr. Dre y el talkbox de Roger Troutman. | G-funk, West Coast, funk. Melodías lentas en legato. |
| Pluck de Four Tet | A | Campanitas de Karplus | — | Un pluck seco y cálido de tu sample al que el peine añade campanitas afinadas en algunas semicorcheas: los plucks orgánicos y brillantes de Four Tet y Caribou. | House orgánico, electrónica melódica, folktrónica. Melodías y acordes cortos. |
| Lead hyperpop | C | Hyperpop roto | — | Un lead brillante y apretado, una octava arriba, que se rompe en bits y salta otra octava en algunos golpes: el hyperpop de SOPHIE, A.G. Cook y 100 gecs. | Hyperpop, pop digital, glitch pop. Melodías rápidas. |
| Pluck de consola | C | Consola de 8 bits | Acorde de NES | Un pluck cuadrado de muy pocos armónicos, corto y seco, en un arpegio de videojuego, con los bits y el muestreo que se rompen a corcheas: el chiptune de Anamanaguchi. | Chiptune, videojuegos, hyperpop. Toca acordes de tres notas. |
| Pluck de jersey club | A | Jersey club con flanger | — | Un pluck brillante que rebota en el ritmo del bombo de jersey club y un flanger que barre cada compás: los sintes de DJ Sliink y del jersey club de 2026. | Jersey club, Baltimore club, club de internet a 140-145 BPM. |
| Lead de dream pop | D | Chorus de dream pop | — | Un lead suave que entra despacio, con el arco del TIMBRE que lo abre al llegar arriba y un vibrato suave y un chorus profundo que se mece entre los lados: las guitarras del dream pop de Beach House y DIIV. | Dream pop, shoegaze, indie electrónico. Melodías lentas. |
| Bleep de 8 bits | C | Grime de 8 bits | Secuencia con acentos | Un pitido cuadrado y staccato de pocos bits en un ritmo cortado a 140: el eskibeat de Wiley y el grime clásico, con la secuencia en la escala. | Grime, UK drill, eskibeat a 140 BPM. |
| Voz de robot | B | Voz de robot | — | Tu sample con la vocal del filtro, sostenido y modulado en anillo a corcheas: la voz metálica de los robots del electro de Kraftwerk y Daft Punk. Mejor con un sample de voz. | Electro, synthpop, intros robóticas. |
| Pluck de tech house | C | Bitcrush en contratiempo | — | Un pluck resintetizado de órgano, nasal y con golpe, con un paso banda que se abre con la fuerza y cruje en cada contratiempo con el Bitcrusher: los stabs del tech house de Chris Lake y Fisher. | Tech house, house de club a 124-128 BPM. Notas sueltas en contratiempo. |
| Lead de wah | C | Wah de funk | — | Un lead de sierra de muchos armónicos con un pico resonante que sube en cada tiempo como el pedal de wah: las guitarras de disco de Nile Rodgers hechas sinte. | Nu-disco, funk, French house. Notas cortas y rítmicas. |

### STEP FX · Teclas y acordes

| Preset | Motor | STEP FX | ARP · SEQ | Qué es | Para qué |
|---|---|---|---|---|---|
| Piano pop brillante | A | Brillo en los tiempos | — | Un piano de tu sample con el macillo real y armónicos agudos sólo en los tiempos fuertes: el empuje de los pianos del pop de radio de Max Martin. | Pop, dance-pop, baladas con ritmo. Acordes en negras. |
| Rhodes de transmisión | A | Transmisión | — | Un piano eléctrico cálido con su macillo, un chorus suave y un filtro de radio que se estrecha y gana grano: los interludios del R&B alternativo de Frank Ocean y del lo-fi. | R&B, neo-soul, lo-fi, interludios. Acordes de séptima. |
| Teclas de boom bap | A | Sampler de 12 bits | Melodía con swing de Dilla | Unas teclas de tu sample con el grano de un sampler de 12 bits y la melodía con el swing de Dilla: el boom bap de J Dilla y Pete Rock. | Boom bap, hip-hop de soul, lo-fi. Toca acordes de cuatro notas. |
| Órgano de formantes | C | Formantes a negras | — | Un órgano de pocos armónicos, sostenido, con un filtro de banda que dice «a-e-o-i» a negras: el órgano vocal del filter house y del French touch. | French house, filter house, nu-disco. Acordes largos. |
| Stab de tech house | A | Stutter de tech house | — | Un acorde corto y apretado de tu sample que tartamudea a fusas en el último tiempo y gana flanger en el cuarto compás: el build de tech house de Fisher y Chris Lake. | Tech house, house de festival. Un acorde por compás. |
| Stab de rave con flanger | C | Flanger de jet | — | Un acorde ancho de sierras resintetizadas con una pasada de flanger de avión cada medio compás: los stabs del French house de Stardust y Thomas Bangalter. | French house, disco filtrado, rave noventero. Acordes cortos. |
| Acordes que respiran | D | Chorus que respira | — | Acordes de sintetizador cálidos, desafinados y anchos, con un chorus que se abre y se cierra a negras: los pads cortos del synthwave de The Midnight y FM-84. | Synthwave, retrowave, pop ochentero. Acordes largos. |
| Piano de interludio | D | Teléfono en el cuarto tiempo | — | Un piano oscuro y blando, con mucho macillo, que flota un poco desafinado en una sala grande y se estrecha como un teléfono en el último tiempo de cada compás: los interludios del hip-hop de Kanye West y Kid Cudi. | Hip-hop, interludios, intros. Acordes en blancas. |
| Teclas de shaker | A | Brillo de shaker | Síncopa | Un piano eléctrico redondo y corto en la síncopa del amapiano, con brillo en los shakers y una puerta corta: las teclas de Kelvin Momo y del private school piano. | Amapiano, private school piano, afro house. Acordes de séptima y novena. |
| Arpa de peine | C | Arpa de peine | Arpa | Un pluck de arpa resintetizado, tocando un arpegio de arpa mientras el peine canta otro en Do mayor séptima: los ambientes luminosos de Tycho y Brian Eno. | Ambient, chillwave, bandas sonoras. Toca acordes. |

### STEP FX · Pads y drones

| Preset | Motor | STEP FX | ARP · SEQ | Qué es | Para qué |
|---|---|---|---|---|---|
| Pad en Do menor | E | Peine en Do menor | — | Granos largos de tu sample, sostenidos y anchos, que el peine hace cantar las notas de Do menor: las texturas afinadas de Amon Tobin y Arca. Macro 1 dispersa los granos. | Ambient oscuro, bandas sonoras, intros. Notas largas o ruido. |
| Drone de quintas | F | Peine de quintas | — | Tu sample estirado en un drone que no se acaba, con la quinta y el subgrave, al que el peine afina en Do y Sol con envíos a la reverb: los pianos procesados de Jon Hopkins. | Ambient, neoclásica, cine. Una nota larga. |
| Pad de muesca | D | Barrido de muesca | — | Un pad ancho de cuatro voces que entra despacio, con un hueco que lo recorre en dos compases como un phaser lento: los pads de Jon Hopkins y Bonobo. | Electrónica melódica, downtempo, ambient. Acordes largos. |
| Pad en tresillos | C | Muesca en tresillos | — | Un pad cálido resintetizado con un hueco que salta en tresillos y un filtro que respira: el balanceo de tres del afro house de Keinemusik. | Afro house, melodic house, organic house. Acordes largos. |
| Pad de casete | A | Casete gastado | — | Tu sample sostenido con los agudos apagados, una cinta que se desafina despacio y algo de grano: el lo-fi de Mac DeMarco y los beats de estudio, como una cinta gastada. | Lo-fi, bedroom pop, chillhop. Acordes largos. |
| Drone metálico | F | Aleteo metálico | — | Un drone grave y oscuro de tu sample, desplazado un poco de frecuencia, que aletea con un anillo muy grave: los pads rotos de Oneohtrix Point Never. | Experimental, ambient oscuro, cine de terror. Una nota larga. |
| Pad del estribillo | D | Coro cada cuatro compases | — | Un pad que se ensancha y brilla en el último compás de cada cuatro, como el estribillo que se abre en el pop electrónico de ODESZA. Macro 1 lo abre. | Pop electrónico, future bass, melodic house. Acordes largos. |
| Textura de datos | E | Glitch de datos | — | Granos cortos y dispersos de tu sample, que el muestreo rompe en ráfagas de errores digitales: el IDM de Autechre y el glitch. La rueda dispersa los granos. | IDM, glitch, experimental, transiciones. Notas largas. |
| Pad de campanas | E | Campanas de anillo | — | Granos brillantes y lentos, una octava arriba, con golpes de campana inarmónica del anillo y su cola de reverb: las texturas de Aphex Twin. | IDM, ambient, electrónica experimental. Acordes largos. |
| Drone tribal | F | Afro house de peine | — | Un drone de tu sample con el subgrave, al que el peine afina en el 3-3-2 del afro house y una muesca que gira despacio: el afro house tribal de &ME y Black Coffee. | Afro house, organic house, intros de club. Una nota larga. |

### STEP FX · Ritmo y efectos

| Preset | Motor | STEP FX | ARP · SEQ | Qué es | Para qué |
|---|---|---|---|---|---|
| Caja de dembow | A | Dembow con peine | — | Un golpe corto y con pegada de tu sample, picado en el ritmo de la caja del dembow con el peine que afina cada golpe: el dembow de El Alfa y Rochy RD. | Dembow, reggaetón, club latino. Una nota sostenida: el patrón hace el ritmo. |
| Acorde de perreo | D | Perreo filtrado | — | Un acorde sostenido y cálido de tu sample, filtrado en el ritmo del dembow, que se abre del todo en el cuarto compás: las intros filtradas del reggaetón de Tainy y Bad Bunny. | Reggaetón, pop urbano, intros y transiciones. Acordes largos. |
| Tamborzão de anillo | A | Tamborzão de anillo | — | Un tambor de tu sample que cae de tono, golpeado en el 3-3-2 y modulado en anillo: el tamborzão metálico del funk carioca de DJ Marlboro y Kevin o Chris. | Funk carioca, baile funk, favela funk. Una nota sostenida. |
| Golpe industrial | A | Anillo industrial | — | Un golpe corto, seco y metálico de tu sample, en una puerta de techno con anillo en los contratiempos: el techno industrial de Surgeon y Ancient Methods. | Techno industrial, EBM, hard techno. Una nota sostenida. |
| Loop de jungle | A | Aliasing de jungle | — | Tu loop de batería o de break, con el grano de los samplers de los 90 en los golpes del breakbeat: el jungle de Goldie y LTJ Bukem. Mejor con un break. | Jungle, drum & bass clásico, breakbeat. Carga un loop de batería. |
| Stab rodante | C | Rollo de drum & bass | — | Un stab ancho de tu sample sostenido, cortado en el patrón de dos pasos del drum & bass y con una banda que barre: el rollo de Sub Focus y Chase & Status. | Drum & bass, liquid, jump-up. Acordes sostenidos. |
| Subida afinada | E | Peine que sube | — | Un ruido de aire de tu sample, sostenido, al que el peine afina subiendo por semitonos durante dos compases: la subida antes del drop del EDM de festival. | Transiciones, builds, EDM. Mantén una nota dos compases. |
| Caída pixelada | A | Muestreo que cae | — | Tu sample sostenido que, en dos compases, se pixela hasta quedarse en ruido de aliasing: el final de frase que se rompe antes del corte. Macro 1 cierra el filtro. | Transiciones, finales de frase, glitch. |
| Campana crujiente | C | Crujido de trap | Plucks de trap | Una campana de trap brillante, que se apaga despacio, crujiente en algunos golpes del compás: las melodías del rage de Playboi Carti y Travis Scott. | Rage, trap, plugg. Melodías de campana en tonalidad menor. |
| Charles de flanger | A | Flanger en contratiempo | Corcheas con acento | Un golpe muy corto y agudo de tu sample, como un charles, con un flanger sólo en las corcheas débiles: los charles del tech house. Mejor con un sample brillante. | Tech house, house, percusión. Una nota sostenida o corcheas. |
| Log drum con brillo | A | Log drum con pico | — | Un log drum de tu sample: golpe grave de madera que cae de tono, con un pico que golpea la síncopa del amapiano y brillo en los shakers: el amapiano de Kabza De Small y Uncle Waffles. | Amapiano, afro house. Una nota grave sostenida: el patrón hace la línea. |
