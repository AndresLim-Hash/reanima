# Presets por géneros para el ARP · SEQ: propuesta (17-12-2026)

Esta propuesta ya recoge tus respuestas:
- cada género trae bajo, acordes, melodía y golpe;
- no se toca el motor: los patrones son de un compás y varían con carriles de distinta longitud y con Probabilidad;
- unos 19 géneros con unos 8 presets cada uno;
- en el menú van en dos grupos nuevos, Urbano y Electrónica.

La colección final (144 presets) está listada en `COLECCION.md`. `python generos.py audio escucha` crea un audio por preset en `docs/presets_generos/escucha` (no se sube al repositorio): cuatro compases del patrón sobre una batería sencilla del género, al tempo orientativo. Los sonidos son sintéticos y muy simples: solo sirven para juzgar el ritmo, no el timbre.

## Cómo se leen los nombres

Cada preset empieza por su papel:
- **Bajo**: notas graves, en el Secuenciador.
- **Acordes**: el acorde entero en golpes. Va en el Arpegiador, con estilo Acorde, porque ahí suena el acorde que tocas.
- **Melodía**: un gancho o frase, en el Secuenciador.
- **Golpe**: una sola nota con el ritmo de un instrumento del género. Sirve para cuando cargas un sample de caja, hat, kick o percusión.

En el menú, el papel se nota en el nombre («Bajo a negras de perreo», «Caja del dembow»…). Cada preset lleva además un texto de ayuda que dice qué rasgo del género representa y su tempo orientativo, siempre como referencia, nunca como regla: los presets siguen el tempo de tu proyecto.

## Lo que el secuenciador puede y no puede representar

**Puede:**
- Pasos de 1/4 a 1/32, también tresillos.
- Acento por paso (Velocidad).
- Duración por paso (Gate).
- Redobles de 2, 3 o 4 golpes dentro de un paso (Repetición). Con ellos salen los redobles de hats del trap y del drill.
- Swing global, del recto al tresillo.
- Probabilidad por paso.
- Carriles de distinta longitud que se desfasan.

**No puede:**
- **Más de 16 pasos.** A 1/16 un patrón dura un compás. Para la segunda mitad de una frase de dos compases (drill, electro, la llamada y respuesta del amapiano) uso una de dos cosas:
  - carriles de distinta longitud: por ejemplo, Notas de 12 pasos contra Paso de 16, así la frase cambia cada compás y se repite cada tres;
  - o pasos de corchea, que dan dos compases.
- **Mover un solo golpe un poco tarde** (la caja «laid-back» del hip-hop). Solo hay swing global, y eso queda en el swing.
- **Deslizar el tono** (los glides del 808). Lo sustituyen notas largas y saltos de octava.
- **Tocar dos instrumentos a la vez.** Cada preset es una línea. La batería completa la pones tú, o con varias pistas de Reanima.

## Los 19 géneros

Tempos orientativos de BeatShuffler (medidos en su biblioteca MIDI) y de las fuentes externas.

### Urbano

1. **Reggaetón y dembow** (88–100; el dembow dominicano, 115–135)
   - Identidad: kick a negras y caja en 3-3-2 (semicorcheas 4, 7, 12 y 15).
   - Variantes: perreo, old school, dembow dominicano más lleno y con fantasmas.
   - *En la muestra.*
2. **Baile funk** (130–150)
   - El tamborzão: kick en 1, 4, 7, 11 y 14 de 16, percusión de atabaque a contratiempo, sub distorsionado.
   - Variantes: mandelão (kick más continuo) y bruxaria (más vacío y oscuro).
3. **Latin club y moombahton**
   - Moombahton: dembow lento, sobre 108–110.
   - Guaracha y aleteo: kick a negras con percusión tribal y campanas; las fuentes no dan un tempo fiable, así que lo trato como orientativo.
   - Latin house: montunos a contratiempo.
4. **Trap** (130–160, que se siente a medio tiempo)
   - Hats con redobles de semicorchea, tresillo y fusa; 808 largo; kick que rodea la caja del 3.
   - Variantes: rage y bounce.
   - *En la muestra.*
5. **Hip-hop** (80–98)
   - Boom bap con swing de semicorcheas (como la MPC: 54–58 %), west coast y lo-fi.
   - Bajos con pocas notas largas.
6. **Drill** (138–145)
   - UK y Nueva York: caja en el 3 del medio tiempo, hats en 3-3-2 y en tresillo, bajo que se desliza entre grados.
   - Melodías de campana más allá de la que ya existe.
7. **Jersey club** (130–145)
   - Los 5 kicks por compás (pasos 1, 5, 9, 12 y 15), redobles rápidos y el sample que rebota.
8. **Dancehall** (85–105)
   - Kick en 3-3-2 sobre corcheas, el riddim con swing de corchea y el aro en contratiempo.
   - Variante moderna con hats a semicorcheas.
9. **Afrobeats** (98–115)
   - Kick en 3+3+2 o en 1 y el contratiempo del 2, shaker continuo con acentos, campana de clave.
   - Distinto del afrobeat de Fela, que ya está en «Latino y del mundo».
10. **Amapiano** (108–115, con swing)
    - Log drum en 1, 4, 8, 11 y 14 contra el kick a negras, shaker, piano jazzístico en contratiempos.
    - *En la muestra.*

### Electrónica

11. **House y deep house** (118–125)
    - Bajo en contratiempo y órgano de Chicago.
    - Acordes de deep house largos con swing y stabs de piano a contratiempo.
    - Distinto del tech house: más armonía, menos bajo de semicorcheas.
12. **Tech house** (124–128)
    - Bajo rodante que esquiva el kick, de una sola nota y muy corto.
    - Palmas con fantasma, percusión sincopada, chops de voz.
    - *En la muestra.*
13. **Afro house** (118–125)
    - Percusión en grupos de 3 sobre el compás de 4 (lo hacen los carriles de 12 contra 16), congas, campanas.
    - Bajo largo y melódico.
14. **Progresivo y melódico** (120–130)
    - Melodic techno y melodic house: bajo de semicorcheas rodante con acento en el contratiempo.
    - Arpegios largos, en tresillo y cinematográficos.
    - No repite el bajo del psytrance que ya existe (las tres semicorcheas tras el kick).
15. **Techno: minimal y hard** (minimal 124–130; hard 145–160)
    - Minimal: una nota en ciclos de 3 o de 5 pasos.
    - Hard techno: rumble a contratiempo y en semicorcheas, stabs industriales y redobles.
16. **UK garage y 2-step** (130–138, con swing)
    - Kick roto del 2-step, órgano, acorde adelantado, hats sueltos con swing.
    - *En la muestra.*
17. **Bassline y speed garage** (135–142)
    - Kick a negras, más recto que el garage.
    - Bajo que salta de octava en semicorcheas (el «wobble» con saltos y gates), órgano de M1.
18. **Breakbeat y electro** (110–135)
    - Kick sincopado del electro y del Miami bass (1, el contratiempo del 2, …).
    - Bajos de 808, breaks con fantasmas.
19. **Drum & bass y jungle** (160–178)
    - Kick del two-step, caja del amen hecha golpe con redobles, bajo de rollers.
    - Acordes de liquid.

## Qué no se toca

- Los 200 presets actuales siguen igual, en su sitio y con su nombre. Los nuevos van al final de la lista, así los proyectos guardados siguen encontrando su preset.
- Ya existen y no se duplican: el bajo de reguetón, el rasgueo y el arpegio de dembow, el bajo y los acordes de garage, las campanas de drill y el bajo de psytrance. Los nuevos aportan otros papeles u otras variantes.
- Ningún preset depende de un tempo: todos siguen el del proyecto.
- El único cambio de código fuera de los presets es el menú: dos submenús, Urbano y Electrónica, dentro de Arpegiador (solo para los acordes) y de Secuenciador.

## De dónde sale

**BeatShuffler** (proyecto propio del autor, solo leído, sin cambios):
- `docs/GENEROS.md` y `docs/GENEROS_ESPECIFICACION.md`: tempos, swing y densidades medidos en la biblioteca MIDI, y fuentes por género.
- `Source/gen/GrooveLibrary.cpp`: los patrones escritos de cada género (dembow, perreo, tamborzão, 2-step, jersey club, drill, amapiano, afro house…).

**Fuentes externas añadidas** (consultadas el 17-12-2026):
- Tech house:
  - [Loopmasters: tech house beat & bass](https://www.loopmasters.com/articles/4300-How-To-Make-A-Tech-House-Beat-Bass-Tutorial)
  - [Native Instruments: tech house](https://www.native-instruments.com/blogs/blog/tech-house)
  - [Splice: basslines by genre](https://splice.com/blog/how-to-make-basslines/)
  - [MusicRadar: bass programming](https://www.musicradar.com/how-to/how-to-program-a-bassline)
- Bassline y speed garage:
  - [Wikipedia: Bassline](https://en.wikipedia.org/wiki/Bassline_house)
  - [Soundtrap: UK bassline](https://blog.soundtrap.com/uk-bassline/)
  - [Syntorial: UK bassline](https://www.syntorial.com/tutorials/uk-bassline)
  - [Mixmag: speed garage and bassline](https://mixmag.net/feature/speed-garage-bassline-trend-popularity-north-sheffield-bota)
- Afrobeats:
  - [Violet Recording: how to make afrobeats](https://violetrecording.com/how-to-make-afrobeats/)
  - [Soundtrap: afrobeats](https://blog.soundtrap.com/how-to-make-afrobeats)
- Amapiano:
  - [Roland: creating amapiano tracks](https://articles.roland.com/?p=67237)
  - [audio.com: what is amapiano](https://audio.com/blog/what-is-amapiano)
  - [Beatstorapon: amapiano beat](https://beatstorapon.com/blog/how-to-make-amapiano-beat/)
  - [RouteNote: amapiano beat](https://create.routenote.com/blog/beatmakers-guide-how-to-make-an-amapiano-beat/)
  - [Splice: amapiano with Kooldrink](https://splice.com/blog/what-is-amapiano-music/)
- Melódico y techno:
  - [Attack Magazine: rolling techno](https://www.attackmagazine.com/technique/beat-dissected/rolling-techno/)
  - [Attack Magazine: warehouse rolling bass](https://www.attackmagazine.com/technique/tutorials/warehouse-rolling-techno-bass/)
  - [Native Instruments: melodic techno](https://www.native-instruments.com/blogs/blog/melodic-techno)
  - [Native Instruments: dark techno](https://blog.native-instruments.com/dark-techno/)
- Baile funk:
  - [Music Production Wiki: Brazilian funk](https://musicproductionwiki.com/articles/how-to-make-brazilian-funk)
  - [Melodigging: tamborzão](https://www.melodigging.com/genre/tamborzao)
  - [Loopcloud: Brazilian funk](https://www.loopcloud.com/cloud/blog/5293-How-to-Make-Brazilian-Funk)
- Guaracha:
  - [Wikipedia: Guaracha (Colombia)](https://en.wikipedia.org/wiki/Guaracha_(Colombia))
  - [TIDAL: guaracha primer](https://tidal.com/magazine/article/tidal-primer-guaracha/1-80936)
  - Son fuentes flojas en el ritmo: lo marco como aproximado.

**Límites de esta investigación:**
- Casi todas las fuentes son tutoriales de producción, no estudios. Cuando dos se contradicen (el kick del afrobeats, el del baile funk), el preset sigue la versión que coincide con los patrones medidos de BeatShuffler.
- Ningún patrón copia una canción ni un preset comercial: son células rítmicas generales del género con notas propias.
