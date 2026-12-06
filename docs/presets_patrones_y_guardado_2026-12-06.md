# Presets de STEP FX y ARP · SEQ, y guardado en dos versiones (06-12-2026)

Sin instalar ni guardar en git.

## 1. STEP FX: 50 presets

**El menú:** está en la línea del título de la pestaña STEP FX, a la derecha.
- Tiene flechas ◀ ▶ para pasar al preset anterior o siguiente.
- Muestra el preset elegido y, si cambias un paso a mano, pasa a decir «Personalizado».

**Al elegir un preset:**
- STEP FX se enciende con sus tres carriles: efecto, ritmo, longitud, profundidad, deslizar y pasos.
- **Inicio** (Transporte / Cada nota / Libre) se queda como lo tengas.

| Categoría | Presets |
|---|---|
| Ritmo y percusión (8) | Pulso de semicorcheas, Galope, Tresillo 3-3-2, Clave son, Acentos de caja, Shuffle en tresillos, Breakbeat, Polirritmo 3 contra 4 |
| Filtros (8) | Barrido lento, Subida de filtro, Wah a corcheas, Escalera de filtro, Paso alto que respira, Acid en pasos, Banda que se mueve, Filtro en tresillos |
| Puerta y stutter (8) | Puerta trance, Stutter a fusas, Cortes de cinta, Puerta en tresillos, Bombeo a negras, Bombeo a corcheas, Morse, Stutter de octavas |
| Movimiento estéreo (6) | Ping-pong a corcheas, Paneo circular, Paneo disperso, Eco que rebota, Ancho que respira, Izquierda, centro, derecha |
| Transición y glitch (6) | Subida de tensión, Bajada, Glitch digital, Parada de cinta, Repetición de final, Saltos de octava |
| Texturas y ambientes (5) | Nube de reverb, Ecos dispersos, Catedral a tiempo, Marea, Destellos |
| Sutiles (5) | Movimiento sutil, Vaivén suave, Aire en los tiempos, Eco discreto, Respiro estéreo |
| Intensos y experimentales (4) | Destrucción rítmica, Caos controlado, Máquina rota, Agujero negro |

Usan los ocho efectos y todos los ritmos (de 1/1 a 1/32, con tresillos), desliz, longitudes distintas que se desplazan
entre carriles (3 contra 4, 5-7-11...) y hasta tres carriles a la vez.

## 2. ARP · SEQ: 50 presets

**El menú:** está en la línea del título del módulo ARPEGIADOR · SECUENCIADOR, con las mismas flechas y el mismo
«Personalizado».

**Qué ajusta cada preset:**
- el patrón (los siete carriles);
- Modo, y Estilo y Octavas (Arp) o Dirección (Seq);
- Ritmo, Swing y Gate;
- y enciende el módulo.

**Qué deja como lo tengas:** la tonalidad, Sync, Tempo, Latch y Densidad.

Las notas son grados de la tonalidad, así que cada preset toca en la tonalidad que tengas puesta.

| Categoría | Presets |
|---|---|
| Arpegios (7) | Subida clásica, Bajada clásica, Sube y baja, Cascada lenta, Ola en tresillos, Subida con quinta, Arpegio de acordes |
| Patrones rítmicos (8) | Síncopa, Tresillo 3-3-2, Galope, Funk, Contratiempo house, Dembow, Shuffle, Clave 2-3 |
| Secuencias melódicas (8) | Melodía en la escala, Bajo caminante, Pregunta y respuesta, Motivo barroco, Ostinato oscuro, Línea ácida, Campanas, Bajo sincopado |
| Notas repetidas (5) | Repetición en semicorcheas, Doble golpe, Trémolo, Repeticiones crecientes, Martillo de octavas |
| Velocidad y duración (5) | Acentos, Crescendo, Staccato, Legato largo, Corto y largo |
| Movimiento y variación (6) | Probabilidad, Péndulo, Paseo al azar, Deriva polirrítmica, Octavas que saltan, Respuesta en eco |
| Minimalistas (3) | Pulso de negras, Dos notas, Fase |
| Complejos (3) | Cinco contra cuatro, Arpegio con giros, Frase larga |
| Resoluciones (5) | Redondas, Negras con puntillo, Tresillos de negra, Corcheas con puntillo, Fusas |

Entre todos usan los 12 ritmos (de 1/1 a 1/32, con puntillos y tresillos), los siete estilos de Arp y las cuatro
direcciones de Seq.

## 3. Guardar preset: dos casillas

El desplegable «Qué guarda» se ha sustituido por dos casillas independientes:
- **Guardar versión solo con parámetros:** toda la configuración, sin el sample. Al cargarla, el sample que tengas se
  queda.
- **Guardar versión con parámetros + sample:** la configuración y el sample original, es decir, el sonido completo.

**Cómo se guardan:**
- Con las dos marcadas salen **dos presets separados**: «Nombre — Parámetros» y «Nombre — Parámetros + Sample». Cada
  uno se carga por su cuenta desde el explorador de presets.
- Con una sola marcada, se guarda solo esa versión.
- Debajo de las casillas se ve el nombre exacto de lo que se va a guardar.

**Protecciones:**
- Una versión nunca sobrescribe a la otra, porque cada una tiene su nombre.
- Si ya existe un preset con ese nombre, Reanima pregunta antes de reemplazarlo.
- Al volver a guardar un preset que cargaste («X — Parámetros + Sample»), el nombre base vuelve a ser «X»: no salen
  sufijos dobles.
- Sin un sample cargado, la casilla del sample se desactiva y lo explica.

Las casillas recuerdan cómo las dejaste la última vez. Los presets antiguos, sin sufijo, se cargan igual que antes.

## Pruebas

**Audit, modo `patrones` (también en la pasada completa): 21 comprobaciones, 0 fallos.**
- Hay exactamente 50 + 50 presets, sin nombres ni ajustes repetidos.
- Cada preset:
  - se aplica y enciende su módulo;
  - el menú lo reconoce;
  - vuelve igual al guardar y abrir el proyecto en otra instancia.
- ARP · SEQ no toca la tonalidad ni Sync.
- Un cambio a mano hace que el menú diga «Personalizado».
- STEP FX con un acorde de pad:
  - cada preset cambia el sonido (el más suave, «Eco discreto», a −28 dB de la señal seca);
  - no aparecen valores raros;
  - los 50 suenan distintos entre sí (los dos más parecidos, a −18,5 dB).
- ARP · SEQ:
  - cada preset toca, con el DAW en marcha y con su propio reloj;
  - todas las notas caen en la tonalidad (Do mayor y Re dórico);
  - con el DAW, la primera nota cae en el compás 1;
  - los 50 tocan distinto.
- Guardado:
  - dos casillas dan dos archivos de tipos distintos;
  - una sola casilla da solo su versión;
  - el archivo de parámetros no lleva ni nombra el sample;
  - guardar una versión no toca la otra;
  - la versión de parámetros pone todo (también STEP FX y ARP) y deja el sample que había;
  - la versión con sample recupera el sample original y todo lo demás;
  - sin sample, la versión con sample no se guarda;
  - los presets antiguos cargan igual.

**Snapshot:**
- Capturas `step_fx_preset.png`, `arp_seq_preset.png` y `guardar_preset.png`, en `docs/capturas_presets_patrones_2026-12-06/`.
- Los dos menús están en su pestaña con 50 presets y muestran el elegido.
- El panel de guardado tiene dos casillas y ningún desplegable.

## Falta

- Probarlo en Live: elegir presets con la canción en marcha, guardar en las dos versiones y abrirlas desde el
  explorador.
