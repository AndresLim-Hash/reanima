# Presets generales renovados, STEP FX en color y flechas corregidas (07-12-2026)

Versión 2.5.0. Todas las pruebas pasan (resultados en el apartado 5).

## 1. STEP FX: un color por carril

- **Colores:** carril 1 rosa (#ff86b4, el color de STEP FX), carril 2 turquesa (#4fd8c4) y carril 3 amarillo (#ffd257). Son colores de la paleta de módulos de Reanima (docs/colores_modulos.md).
- **Dónde se ve el color:** en el título «CARRIL n», el borde y la franja de la tarjeta, el contorno de los tres menús, las barras de los pasos y los deslizadores de Profundidad y Deslizar.
- **Estados:** un carril apagado (efecto «—») atenúa su color. Los pasos fuera de la longitud del carril se ven tenues. El paso que suena se marca con un recuadro blanco, que antes era naranja y se confundía con el amarillo del carril 3.
- **Tamaño:** cada carril va en su tarjeta, separadas 10 px. Los carriles son algo más bajos que antes porque arriba se añade una regla con los números de paso (1, 5, 9… 61; cada 16 pasos, más clara).
- **Adaptación:** el tamaño sigue a la ventana como antes. La zona de pasos, el arrastre y el doble clic usan las mismas medidas que el dibujo, así que la edición no cambia.
- Captura: docs/capturas_presets_actuales_2026-12-07/step_fx_preset.png.

## 2. SIGUIENTE / ANTERIOR

- **Causa:** las flechas recorrían los presets en el orden en que están escritos en el código: primero los presets originales y los 150 de la ampliación, luego los añadidos en la 2.1.0 y después los de la 2.4.0. El menú, en cambio, los agrupa por categorías. Al acabar una categoría, la flecha saltaba al siguiente del código, que podía ser de cualquier otra categoría. En los menús de STEP FX y ARP · SEQ pasaba lo mismo con sus submenús.
- **Corrección:** las flechas siguen ahora el orden del menú. Los presets de fábrica se recorren categoría tras categoría, y después vienen los tuyos. Lo mismo vale para los 200 de STEP FX y los 200 de ARP · SEQ (primero Arpegiador y luego Secuenciador, cada uno por sus submenús). Del último de una categoría se pasa al primero de la siguiente, y hacia atrás igual.
- **Hallazgo:** «Marimba de madera» estaba dos veces (Natural e Híbrido). Con el mismo nombre, las flechas no podían distinguirlas. Se ha quitado la de Híbrido, que era una de las 50 redundantes.
- **Prueba nueva (ReanimaSnapshot, modo manual):** pulsa SIGUIENTE 299 veces y ANTERIOR 299 veces sobre los 300. Comprueba el nombre en cada paso, que no haya nombres repetidos y que los parámetros cargados coincidan con los del preset elegido en el menú. También da la vuelta completa a los 200 de STEP FX y a los 200 de ARP · SEQ en los dos sentidos.

## 3. Depuración: 50 presets quitados

Aprobada el 07-12-2026. La lista con el parecido, las diferencias y el motivo de cada pareja está en docs/depuracion_presets_2026-12-07.md. Los 250 que se quedan no se han tocado, salvo el nivel de «Piano de house noventero», que es nuevo. Los recortes de nivel de los 50 quitados se han retirado de FactoryLevels.inc.

## 4. Los 50 nuevos

Hay cuatro categorías nuevas, colocadas en el menú después de «Efectos a ritmo».

Entre los 50 usan los seis motores (A 23, C 17, B 3, D 3, E 2, F 2). 20 traen un patrón de ARP · SEQ y 19 uno de STEP FX. También usan envolventes, filtros (LP, HP, BP, Vowel y los circuitos OSR, MS2 y SMP), TIMBRE (Mecanismo: piano real, tecla, púa, soplo real y pulsado real), LFO, MACROS, MATRIZ (velocidad, LFO, Env 2, azar, rueda y macro), WARP, unísono y FX.

Saturación solo donde el estilo la pide y nunca en los que traen patrón: «Mandelão» y «808 sucio».

| # | Preset | Categoría | Tipo | Motor | ARP · SEQ | STEP FX | Qué es |
|---|---|---|---|---|---|---|---|
| 1 | **Perreo nocturno** | Urbano latino | lead | C | — | — | Un pluck resintetizado, corto y redondo, que se desliza entre notas, con chorus y un eco a corchea con puntillo: el lead mínimo del reggaetón de Tainy, un solo sonido que lleva todo el tema. |
| 2 | **Bajo de dembow** | Urbano latino | bajo | C | Bajo de reguetón | Bombeo de medio tiempo | Sub redondo y mono que se desliza entre notas, con el patrón de bajo del reggaetón y un bombeo de medio tiempo: el bajo que empuja el dembow dominicano. |
| 3 | **Dembow futurista** | Urbano latino | rítmico | A | — | Dembow | El sample picado con una capa de granos, con el ritmo del dembow en el volumen y ecos que rebotan: el dembow electrónico y metálico de la escena de Santo Domingo y Ciudad de México. |
| 4 | **Vocal de perreo** | Urbano latino | voz | B | — | Puerta de vocal chop | Tu sample como un vocal chop con la vocal del filtro y una puerta a semicorcheas, como los coros cortados del reggaetón de estudio de Bad Bunny. |
| 5 | **Requinto de bachata** | Urbano latino | pluck / guitarra | D | Arpegio de guitarra clásica | — | Una púa limpia y brillante que puntea el arpegio por el acorde, con un chorus que la abre y un eco corto: el requinto de la bachata de Romeo Santos y de Aventura, que adorna cada acorde. |
| 6 | **Metales de merengue** | Urbano latino | metales / stab | C | Corcheas con acento | — | Metales resintetizados, con el filtro que se abre en cada golpe y un ataque de soplo, tocando con acentos en corcheas: los mambos de metales del merengue de Juan Luis Guerra y del merengue de orquesta. |
| 7 | **Acordeón de cumbia digital** | Urbano latino | melódico | C | Acordeón de cumbia | — | Una lengüeta resintetizada con el aire del soplo y un chorus que la desafina un poco, tocando el patrón de acordeón: la cumbia digital de ZZK y Chancha Vía Circuito. |
| 8 | **Cumbia rebajada** | Urbano latino | lead / textura | A | — | — | El sample tres semitonos abajo, más lento y oscuro, con un trémolo que flota y una sala de cinta: la cumbia rebajada de los sonideros de Monterrey. |
| 9 | **Tamborzão** | Urbano latino | percusión | A | — | Tresillo 3-3-2 | Un golpe de tambor hecho de tu sample, con el tono que cae y el ritmo del tresillo en el volumen: el tamborzão del funk carioca de DJ Marlboro. |
| 10 | **Mandelão** | Urbano latino | bajo saturado | C | — | — | Sub grave que cae de tono con una saturación cálida y sostenida: el bajo del mandelão de São Paulo y del funk paulista de DJ GBR. La saturación es parte del sonido. |
| 11 | **Piano de brega funk** | Urbano latino | keys | A | Síncopa | — | Un piano brillante y corto que salta en síncopa con un eco ping-pong: los teclados relucientes del brega funk de Recife. |
| 12 | **Sintes de Tainy** | Urbano latino | pad | D | — | Bombeo de medio tiempo | Un pad cálido y ancho que entra despacio, con el filtro que respira y un bombeo lento: la atmósfera de los temas lentos del reggaetón actual, entre el R&B y el ambient. |
| 13 | **Campana de trap latino** | Urbano latino | campana | C | Plucks de trap | — | Una campana brillante de muchos armónicos que se apaga despacio, picada en el patrón de plucks del trap y con un eco ping-pong ancho: las melodías de campana del trap latino de Puerto Rico. |
| 14 | **Neoperreo** | Urbano latino | lead | A | — | Stutter a fusas | Un lead digital y frío con el desplazamiento de frecuencia del Bode y un tartamudeo a fusas: el sonido de club del neoperreo de Tomasa del Real. |
| 15 | **Órgano de 2-step** | Garage y bass | stab / órgano | C | — | Bombeo de garage | Un órgano de pocos armónicos, corto y con golpe, que bombea con el bombo partido: los acordes de órgano del UK garage de finales de los 90 y del revival de 2026. |
| 16 | **Bajo de speed garage** | Garage y bass | bajo | A | — | — | Un bajo mono que se desliza, con el filtro que se abre y se cierra en cada nota: el bajo «que habla» del speed garage, de vuelta en 2026. |
| 17 | **Acordes de Virji** | Garage y bass | acordes / pluck | A | Acordes de garage | Bombeo con swing | Acordes picados con swing en el patrón del garage y un bombeo que sigue al bombo: el UK garage nuevo de Sammy Virji y Interplanetary Criminal. |
| 18 | **Vocal chop de garage** | Garage y bass | voz | B | — | Troceado de Fred again.. | Tu sample cortado en trozos que tartamudean a tiempo, con la vocal del filtro moviéndose y sala: los vocal chops de Fred again.. y de KETTAMA. |
| 19 | **Bleep de grime** | Garage y bass | lead | C | Secuencia con acentos | — | Un pitido cuadrado de pocos armónicos, seco y staccato, en una secuencia con acentos: las melodías de videojuego del eskibeat de Wiley y del grime de 140 BPM. |
| 20 | **Sub de grime** | Garage y bass | bajo | C | — | — | Un sub cuadrado que cae una octava al empezar cada nota y se desliza entre ellas: el bajo de golpe del grime de Skepta y JME. |
| 21 | **Bassline de Niche** | Garage y bass | bajo | C | Bajo de garage | — | Un bajo de órgano con el filtro que se mueve a corcheas, tocando el patrón del garage: el bassline house de Sheffield y de «Heartbroken» de T2. |
| 22 | **Coro de future garage** | Garage y bass | pad / voz | F | — | — | Tu sample convertido en un coro sostenido por el Drone Maker, con la octava de arriba y la vocal del filtro, lejano y sin brillo: los coros fantasma del future garage de Jamie xx y Mount Kimbie. |
| 23 | **Golpes de jersey club** | Garage y bass | stab | A | — | Stutter de octavas | Un golpe corto y brillante que salta de octava en el patrón del jersey club y rebota en estéreo: los stabs del jersey club de DJ Sliink. |
| 24 | **Reese de UK bass** | Garage y bass | bajo | A | — | — | Seis voces desafinadas que se mueven despacio con un phaser: el reese limpio y ancho del UK bass de Overmono y Joy Orbison, sin distorsión. |
| 25 | **Rave de Overmono** | Garage y bass | stab | A | — | Huecos de breakdown | Un stab de rave en acordes, ancho, con el filtro que se mueve por compases, mucha sala y huecos que dejan respirar el compás: la euforia de rave de Overmono. |
| 26 | **Subida de garage** | Garage y bass | transición | E | — | Subida de tensión | Una nube de granos que sube de tono y de densidad mientras el filtro se abre, con la tensión en los pasos: la subida antes del drop del garage y del bass. |
| 27 | **Log drum** | Club | bajo percusivo | C | Bajo sincopado | — | Un golpe grave que cae de tono como un bombo afinado, con cuerpo de bajo y un poco de sala: el log drum del amapiano de Kabza De Small y DJ Maphorisa. |
| 28 | **Teclas de amapiano** | Club | keys | C | Golpes de gospel | — | Un piano eléctrico resintetizado, suave y redondo, con un chorus profundo y mucha sala, en los golpes de acordes del gospel: los acordes de Rhodes del amapiano de Kelvin Momo. |
| 29 | **Kalimba de afro house** | Club | pluck | D | Afrobeat entrelazado | — | Una kalimba pulsada en el patrón entrelazado del afrobeat, con eco en tresillos: el afro house hipnótico de Black Coffee y Keinemusik. |
| 30 | **Campana de Keinemusik** | Club | campana | C | Kotekan de gamelan | — | Una campana de pocos armónicos con un eco corto y una sala amplia, que suena en el kotekan del gamelan: las campanas de Rampa y &ME. |
| 31 | **Stab de hard groove** | Club | stab | A | — | Reverb en los contratiempos | Un golpe corto y metálico con la reverb que se abre sólo en los contratiempos: el techno de groove duro y percusivo, a 140 BPM. |
| 32 | **Rumble de techno** | Club | bajo / textura | A | — | Bombeo de techno | Tu sample como un golpe grave que se alarga en una reverb oscura sin agudos y bombea con el compás: el rumble del techno de Berlín. |
| 33 | **Hipnosis de Rrose** | Club | secuencia | A | Hipnosis minimal | — | Un pulso que se repite con pequeños cambios de filtro al azar y un eco largo: el techno hipnótico y minimalista de Rrose. |
| 34 | **Grito de tech house** | Club | voz | B | — | Ecos en los contratiempos | Un trozo de voz corto, agudo y con eco a corchea, que aparece en el contratiempo: los gritos y ganchos de voz del tech house de FISHER y Chris Lake. |
| 35 | **Bajo de tech house** | Club | bajo | C | Bajo de house | — | Un bajo corto y gordo que rueda en el patrón del house, con el filtro que se abre con la fuerza: el bajo rodante del tech house. |
| 36 | **Pad de Afterlife** | Club | pad | F | — | — | Un drone oscuro y ancho hecho del sample, con la quinta y la octava de abajo, el filtro que se mueve muy despacio y una sala enorme: los pads del melodic techno de Tale Of Us y Anyma. |
| 37 | **Arpegio de Afterlife** | Club | arpegio | A | Rodante progresivo | Puerta con acentos | Un arpegio progresivo que rueda con acentos de puerta, un eco a corchea con puntillo y sala larga: los arpegios del melodic techno de Anyma. |
| 38 | **Piano de house noventero** | Club | keys | A | Contratiempo house | — | Un piano brillante y corto en acordes, con un compresor que lo aprieta y una sala pequeña: los pianos de house de los 90, de vuelta en el house actual. |
| 39 | **808 largo** | Hip-hop y trap | bajo | C | — | — | Un sub casi senoidal, largo y mono, que se desliza de nota a nota con un golpe al principio: el 808 limpio del trap de Metro Boomin. |
| 40 | **808 sucio** | Hip-hop y trap | bajo saturado | C | — | — | El 808 con una saturación que le da armónicos y se oye en altavoces pequeños, y deslizamientos largos: el 808 del UK drill y del phonk. La saturación es parte del sonido. |
| 41 | **Lead de rage** | Hip-hop y trap | lead | A | — | — | Siete voces de sierra muy desafinadas y brillantes, con chorus y una sala corta: el lead zumbante del rage de Playboi Carti y F1LTHY. |
| 42 | **Campanas de Brooklyn** | Hip-hop y trap | campana | C | Campanas de drill | — | Una campana oscura y limpia en el patrón de campanas del drill, con un eco y sala: las melodías de campana del drill de Nueva York y Londres. |
| 43 | **Teclas de pluggnb** | Hip-hop y trap | keys | A | Neo-soul | — | Un piano eléctrico de cristal con chorus y un brillo suave, en acordes del neo-soul: los teclados relucientes del pluggnb de Summrs y Autumn! |
| 44 | **Teclas de Dilla** | Hip-hop y trap | keys | A | Melodía con swing de Dilla | — | Un teclado gastado, oscuro y que se desafina un poco como una cinta, tocando con el swing de J Dilla: el boom bap y el lo-fi de Madlib. |
| 45 | **Soul acelerado** | Hip-hop y trap | voz / sample | A | — | — | Tu sample cinco semitonos arriba, con el brillo y la voz «de ardilla» de los samples de soul acelerados de Kanye West y Just Blaze. |
| 46 | **Flauta de trap** | Hip-hop y trap | lead | A | — | Eco de corchea con puntillo | Una flauta aguda y aireada, una octava arriba, con vibrato, eco a corchea con puntillo y una sala amplia: el sample de flauta de «Mask Off» de Future, hecho de tu sonido. |
| 47 | **Pluck de jerk** | Hip-hop y trap | pluck | A | — | Octavas en tresillos | Un pluck corto y brillante que salta por octavas en tresillos, seco y con eco: los sintes rebotados del jerk actual. |
| 48 | **Pad de Astroworld** | Hip-hop y trap | pad / textura | E | — | — | Granos del sample estirados, al revés en parte y muy anchos, con el filtro que respira: los pads psicodélicos y oscuros del trap de Travis Scott. |
| 49 | **Lead de Mike Dean** | Hip-hop y trap | lead | A | — | — | Un lead mono de sierra que se desliza entre notas, con vibrato que entra con la rueda y un eco largo: los solos de sinte de Mike Dean al final de los temas. |
| 50 | **Parada de trap** | Hip-hop y trap | transición | A | — | Parada de cinta | La nota frenada como una cinta al final de la frase, con un eco que se queda: la parada antes del drop del trap. |

### Investigación

Las referencias de cada escena se tomaron de informes y guías de producción de 2025-2026. Las fuentes se resumen aquí con sus enlaces.
- **UK garage y speed garage:** revival de 2026, impulsado por TikTok y por el crecimiento del speed garage en Splice (Splice, "7 EDM trends… 2027"; theproducerschool.com sobre Kettama, Sammy Virji e Interplanetary Criminal; technoairlines.com).
- **Reggaetón y dembow:** producción más melódica, con uno o dos sonidos que llevan el tema (SoundCloud «Reggaeton's Next Wave», «Dembow futurístico»; Berklee, «Dembow explained»; orphiq.com).
- **Funk carioca y mandelão:** tamborzão hacia 130 BPM, mandelão con bajos graves y vocal chops, brega funk con pianos sincopados (Splice, «Brazilian funk vs phonk»; Wikipedia, «Funk carioca»; Loopcloud).
- **Cumbia digital:** ZZK, Chancha Vía Circuito, cumbia rebajada (cumbia.fm, Sounds and Colours, Soundtrap).
- **Amapiano y afro house:** el log drum como bombo afinado de FM, entre 108 y 115 BPM, con Rhodes y pads (Roland Articles, Splice con Kooldrink, Native Instruments).
- **Techno:** hipnótico y repetitivo (Rrose); hard groove que evoluciona hacia un diseño de sonido más pulido (Magnetic, fourfourmag).
- **Trap y hip-hop:** rage (+207 % en Splice), jerk y pluggnb, con keys eléctricas, campanas de cristal y 808 (Splice y MIDiA, «Sounds of 2025»; The Fader; Soundtrap). Fred again.. y los vocal chops como textura (MusicRadar, Attack Magazine).

## 5. Comprobaciones

- **Banco:** 300 presets, todos con nombre único.
- **Flechas:** SIGUIENTE 299/299 y ANTERIOR 299/299 en el orden del menú, sin saltos ni repeticiones, pasando por 19 cambios de categoría. Los parámetros cargados con las flechas coinciden con los del menú. STEP FX y ARP · SEQ: 200/200 en cada sentido.
- **Nivel:** los 50 nuevos están igualados a −24,5 LUFS ±1 con cuatro samples (chelo, pluck, voz y piano), y ninguno pasa de −1,5 dBTP. «Rumble de techno» queda unos 2 dB más bajo, porque su compresor frena la subida.
- **Variedad:** se repitió el análisis de parecidos sobre el banco final. Cinco de los nuevos salían demasiado cerca de presets existentes, así que se rehicieron: «Piano de merengue» pasó a ser «Metales de merengue», «Cuerdas de Burial» pasó a ser «Coro de future garage», y «Requinto de bachata», «Campana de trap latino» y «Teclas de amapiano» cambiaron de timbre y de patrón. En una segunda revisión, «Perreo nocturno» pasó a resíntesis con glide y «Flauta de trap» subió una octava y ganó un eco a tiempo, porque seguían algo cerca de «Martillo de bus» y «Flauta con aliento». En el análisis final ninguno de los 50 nuevos está entre las 50 parejas más parecidas del banco (research/parecidos_2026-12-07/final3).
- **Guardado:** los 50 nuevos se guardan como preset propio y se recuperan iguales en otra instancia (Audit: 50/50, comparando mandos, efectos y patrones).
- **Pruebas:** Audit completa 730 comprobaciones, 0 fallos; ReanimaSnapshot «UI OK» y modo manual sin fallos; RtCheck y ReanimaTests ALL PASSED.

## Para escuchar

En release/escucha_presets_nuevos_2026-12-07/ están los 50 nuevos, cada uno con un pluck y con un piano. Están grabados sin DAW, así que ARP · SEQ y STEP FX van con su propio reloj.
