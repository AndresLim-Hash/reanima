# Reanima — auditoría integral y pruebas extremas (08-12-2026)

**Punto de partida:** Reanima 2.8.0, commit `6152d78` (rama `beta-master-valvula`), la versión instalada.

**Resultado:** no hay commit; las correcciones están sin confirmar encima de `6152d78`.
- **Instalado para probar en Live:** el binario con las correcciones X01-X09 (VST3 sha `320ae19b`). La 2.8.0 queda copiada en `backups/instalado_antes_auditoria_2026-12-08`.
- **Compilado en `build/`, sin instalar:** los textos del tour «resucitar un alma».

**Datos, scripts y salidas de cada prueba:** `research/auditoria_2026-12-08/`.
- Registro de hallazgos: `hallazgos.md`.
- Batería final sobre el binario corregido: `final/`.

**Archivos para escuchar:** `release/escuchar_auditoria_2026-12-08/`.

> **Cómo leer los estados**
> - **SUPERADA:** la prueba se ejecutó y cumplió su criterio.
> - **FALLIDA:** se ejecutó y no lo cumplió.
> - **PENDIENTE:** falta ejecutarla.
> - **NO EJECUTABLE EN ESTE ENTORNO:** la herramienta no existe aquí.
> - **REQUIERE VALIDACIÓN AUDITIVA O EN HOST REAL:** la medida no basta; hace falta tu oído o tu host.
>
> Nada que cambie el sonido se ha aplicado: va como **propuesta**. El motor A no se ha modificado.

---

## A. Estado general

**Salud del plugin: buena.**
- No hay hallazgos críticos (C).
- Se encontraron 9 hallazgos:
  - 1 alto, ya corregido (X09);
  - 2 medios corregidos (X01, X02);
  - 4 bajos corregidos (X03, X04, X05, X08);
  - 2 que cambian el sonido y quedan como propuesta (X07 medio, X06 bajo).
- Todas las baterías automáticas pasan sobre el binario corregido. Hay dos excepciones:
  - un fallo conocido de HostCheck, que es un comportamiento previsto (ver E);
  - la memoria en la resistencia de 300 min, que la comprobación marcó por 1,2 MB. La de 600 min muestra que se estabiliza y no es una fuga (ver F).

**Problemas críticos encontrados:** ninguno.

**El más grave, ya corregido: X09.** Al apagar el interruptor FX, el plugin vaciaba de golpe todos los efectos que se habían elegido alguna vez en cualquier ranura.
- Lo encontró la prueba de resistencia de 300 minutos: un bloque llegó a tardar 4,4 veces su tiempo, lo que en un host es un corte de audio.
- Ahora solo se vacían los efectos que han sonado, uno por bloque.
- El audio es idéntico al bit.
- 0 errores de memoria con AddressSanitizer (pruebas, RtCheck, auditoría completa y 15 min de concurrencia).
- 0 cuelgues, 0 cierres, 0 valores no numéricos, 0 notas colgadas.
- Pico verdadero ≤ −1 dBTP en los 1 050 renders de presets.

**Principales riesgos restantes:**
1. **X07:** clic en el motor A con Warp al acabar el sample (propuesta; necesita tu aprobación y tu oído).
2. **X06:** EDICIÓN en B-D con proyectos anteriores a la 2.2.0, y fundidos sin límite en el motor (propuesta).
3. **Caso extremo:** motor C con todos los efectos y 32–36 voces a 96 kHz con bloque de 64 supera el tiempo disponible en la mayoría de bloques. A 48 kHz no pasa.
   - Ya ocurría antes de esta auditoría y ha mejorado algo.
   - Mejorarlo exige tocar la resíntesis de C o limitar voces: necesita tu aprobación.
4. **Sin probar en host real en esta sesión:**
   - en Live, la parte funcional y el corte de X09 están probados; X01 y X02 esperan tu oído;
   - macOS/AU no se puede probar en este equipo.

### Hallazgos

| ID | Gravedad | Área | Hallazgo | Estado |
|---|---|---|---|---|
| X09 | **A** | FX · tiempo real | Al apagar el interruptor FX, el plugin vaciaba de golpe, en un solo bloque, todos los efectos elegidos alguna vez en cualquier ranura: un bloque de hasta 6,6 ms, cuando el tiempo disponible es 0,67 ms. En un host, un corte de audio. Lo encontró la prueba de resistencia de 300 minutos. | **Corregido** (audio idéntico al bit; 6,6 → 0,38 ms) |
| X07 | **M** | Motor A · Warp | Clic al llegar al final del sample. Se da con Warp en Tonos o Textura, tocando por debajo de la nota del sample y manteniendo la nota más allá de su duración: el original deja de sonar de golpe mientras la cama sigue. En «Voces del más allá» con un pluck, el salto es de −13,7 dBFS (27 veces el paso normal de la señal). | **Propuesta** (es el motor A: no se toca sin tu aprobación) |
| X06 | B | EDICIÓN en B-D · compatibilidad | Hay dos problemas. (1) Desde la 2.2.0, B-D obedecen las líneas de EDICIÓN, así que un proyecto anterior con las líneas movidas suena distinto. (2) El motor no limita los fundidos a la región, como sí hace la página: con valores llegados por automatización o por los dados, D queda casi mudo. | **Propuesta** (cambia el sonido) |
| X01 | M | Host · cola | La cola declarada al host no contaba los ecos ni la reverb de STEP FX: un render offline o una pista suspendida podían cortarlos. | **Corregido** |
| X02 | M | Historial · proyectos | Abrir un proyecto sin sample conservaba el historial anterior. Además, si un mando se había movido en los 250 ms previos, Deshacer devolvía todo el proyecto anterior. | **Corregido** |
| X03 | B | Avisos del compilador | Hay 33 avisos únicos en /W4 + /analyze. Dos son defectos reales (una variable muerta y un nombre que tapaba a otro); los demás son falsos positivos, revisados uno a uno. | **Corregido** |
| X04 | B | Código muerto | Cinco funciones que nada llamaba. | **Quitadas** |
| X05 | B | Pruebas | Dos ejecuciones simultáneas de la auditoría compartían carpeta temporal: una borraba los archivos de la otra. | **Corregido** (carpeta propia por ejecución) |
| X08 | B | Pruebas | Las esperas al análisis del sample en la auditoría (6-12 s como máximo) eran cortas bajo AddressSanitizer, que va de 2 a 5 veces más lento: 7 falsos fallos. | **Corregido** (hasta 60 s; en Release no cambia nada porque la espera termina en cuanto acaba el análisis) |

---

## B. Código

**Archivos inspeccionados**
- Todo `Source/`: 78 archivos, unas 50 000 líneas (motores, procesador, editor, efectos, MASTER, biblioteca, análisis tonal, presets).
- Los 20 archivos de `tests/`.

**Análisis estático (MSVC /W4 + /analyze sobre todo el plugin): SUPERADA.**
- 33 avisos únicos, revisados uno a uno.
- Dos son defectos reales, ya corregidos (X03):
  - `twoStep`, una variable que nadie usaba;
  - `gap`, un nombre que tapaba a otro en el editor.
- Los 31 restantes son falsos positivos:
  - relleno por alineación intencionado;
  - pila grande en arranque;
  - desplazamientos acotados;
  - punteros que no pueden ser nulos;
  - índices limitados con `std::min`/`jlimit`;
  - una conversión en la válvula del MASTER aprobada, que no se toca.

**Código muerto: SUPERADA (X04, quitado).** Cinco funciones que nada llamaba:
- `Catalogue::cancelWork`;
- `Catalogue::findByPrint`;
- `SampleBrowser::listFolder` (declarada y nunca definida);
- `chordIsMinor`;
- `readCubicWrap`.

**Código duplicado:** solo los dos bucles de la válvula del MASTER (Suave e Intenso). Están especializados a propósito y la válvula está aprobada: **no se toca**.

**Memoria y concurrencia**
- AddressSanitizer en pruebas, RtCheck y la auditoría completa: 0 errores.
- Prueba nueva de concurrencia: un hilo de audio sin pausa mientras el hilo de mensajes cambia presets, samples, dados, deshacer, proyectos, ventana, frecuencia y bloque.
  - Release, 300 s: 748 240 bloques, 1 079 operaciones, 0 fallos.
  - ASan, 15 min: 412 704 bloques, 0 errores de memoria.
- Defecto encontrado: X02 (historial al abrir un proyecto), corregido.

**Simplificaciones**
- Realizadas: X03 y X04, que quitan código sin cambiar lo que hace el binario.
- En total, los cambios de esta auditoría tocan 14 archivos de `Source/` (+98 / −48 líneas). Desglose:
  - correcciones: X01, X02 y X09;
  - limpieza: X03 y X04;
  - textos del tour «resucitar un alma», en `Guide`, `TabGuides` y `PluginEditor` (ver G).
- Y tocan 4 de `tests/` con las pruebas nuevas (+817 / −40 líneas).
- No se proponen más. El resto del código duplicado son variantes por motor especializadas a propósito; unificarlas cambiaría el sonido o el coste.

## C. Audio

**Regresión de calidad: SUPERADA.**
- 120 archivos de la biblioteca × 6 motores × 6 casos = 4 320 casos, comparados con el 01-12.
- A-D no empeoran.
- C mejora: fidelidad mediana de 2,99 a 2,31 dB.
- Los 3 casos marcados de F son el «dron limpio» aprobado y variación aleatoria del dron (misma envolvente ±1 dB).

**Presets de fábrica por la cadena completa: SUPERADA.**
- 350 presets × 3 samples = 1 050 renders a 48 kHz.
- 0 no finitos, 0 en silencio.
- Pico verdadero máximo −1,05 dBTP.
- En mono, ningún render pierde más de 6 dB.

**Motor A, latencia y tono: SUPERADA.**
- Latencia cero y polaridad correcta a 44,1/48/88,2/96 kHz con bloques de 16 a 1024.
- Afinación exacta.
- B-F suenan desde la nota.

**Diferencia por tamaño de bloque: SUPERADA, con una aclaración.**
- ClickCheck con bloques de 64, 512 y 37, sobre los 350 presets:
  - los clics marcados con 64 y con 512 son los mismos;
  - 0 bloques tarde con 64.
- El audio no es idéntico al bit entre 64 y 512: en 116 presets la diferencia máxima pasa de −30 dB. Lo he investigado en 6 de ellos (sub con glide, dos ARP, campana con unísono, pad, diodo):
  - **lo que no cambia:** las notas salen en la misma muestra (±1) y la envolvente coincide a ±0,5 dB;
  - **lo que cambia es la fase y la textura:**
    - el glide y la modulación se calculan cada 32 muestras, y esa rejilla vuelve a empezar en cada nota y en cada borde de bloque;
    - el azar de los granos, los parciales y el unísono se reparte por esos tramos;
  - no se ha quitado nada para descartarlo: con FX, STEP FX y la MATRIZ apagados, o con el azar fijado por tecla, sigue igual;
  - es como tocar la misma nota dos veces. No es un defecto y no cambia el ritmo ni el nivel.
- El 06-12 se midió «idéntico al bit» con otra prueba: instancias limpias y notas que no se pisan. ClickCheck toca notas que se solapan, se roban y se cortan, y ahí la rejilla de 32 muestras se nota.
- ClickCheck tiene ahora dos opciones para estas pruebas, `SETTLE` (esperar al análisis) y `KEYSEEDS` (azar por tecla), y guarda también el render de 512.

**Defectos detectados**
- **X07 (M), motor A con Warp.** Clic medido de −13,7 dBFS, 27 veces el paso normal.
  - **REQUIERE VALIDACIÓN AUDITIVA.** Archivos para escuchar:
    - `release/escuchar_auditoria_2026-12-08/X07_clic_Voces_del_mas_alla_Pluck_2.05s.wav`;
    - `X07_clic_motorA_reverse_-12_Textura_2.05s.wav`;
    - la referencia sin Warp, `X07_referencia_motorA_reverse_-12_RePitch.wav`.
  - Propuesta: que los granos ya empezados terminen con un fundido de un grano (60 ms) en vez de cortarse.
  - No aplicada: es el motor A.
- **X06 (B), EDICIÓN en B-D.** Propuesta, no aplicada.
- Las marcas de clic restantes de los detectores (109 presets) son distorsión o lo-fi a propósito, ataques del pluck y golpes del loop. Coinciden con el 01-12.

**Pruebas auditivas: REQUIERE VALIDACIÓN AUDITIVA.** En esta auditoría no se ha cambiado ningún sonido, así que no hay A/B nuevo que escuchar. Solo X07, si quieres aprobar el arreglo.

## D. Rendimiento

Medidas con `ReanimaCpuBench` con el equipo libre, en los mismos escenarios que el 23-11. Detalle en `research/auditoria_2026-12-08/cpu/` y en `comparacion_con_23-11.txt`.

| Configuración | Escenarios | Media frente al 23-11 |
|---|---|---|
| 48 kHz / 64, base y todo | 97 | −5,2 % |
| 32 voces, todo y nuevo, 48 kHz / 64 | 49 | −6,9 % |
| 128 muestras a 44,1 / 48 / 88,2 / 96 kHz | 97 | −9,3 % |
| 64 muestras a 44,1 / 88,2 / 96 kHz | 73 | −10,3 % |
| 256 muestras a 44,1 / 48 / 96 kHz | 73 | (nueva, sin referencia) |
| LOOP a 120 BPM, 48 kHz / 64 | 17 | +3,4 % (ruido) |

**Frecuencias y buffers probados: SUPERADA.**
- 44,1, 48, 88,2 y 96 kHz.
- Bloques de 64, 128 y 256 en CpuBench.
- 16 a 2048 en la auditoría, la concurrencia y pluginval.
- 37 y 512 en ClickCheck.

**Picos**
- Sesión de 10 min con cambios de preset: peor bloque 82 %, 0 por encima del 100 % (antes 602).
- Motor F a 88,2/96 kHz con todo: de miles de bloques por encima a 0–2.
- Render de presets: peor bloque 3,50 ms de 5,33 con el equipo libre.
- ClickCheck con bloque de 64: peor bloque 1,03 ms de 1,45, 0 tarde.

**Pico encontrado y corregido: X09, el interruptor FX.**
- Al apagarlo se vaciaban de golpe todos los efectos creados en todas las ranuras.
- Antes: 6,6 ms en un bloque de 0,67 ms, y en la resistencia bloques de hasta el 444 % de su tiempo.
- Ahora: 0,38 ms (57 %), y en la resistencia el peor bloque queda en el 83 %.
- Queda el coste de vaciar un Delay de 6 s ya escrito, unos 0,4 ms a 96 kHz, una vez por apagado.

**Cuello de botella:** motor C (resíntesis) con todos los efectos y 32–36 voces.
- A 96 kHz con bloque de 64, 9 569 de 12 000 bloques superan el tiempo disponible (antes 10 239).
- A 88,2 kHz: 533 (antes 14 684).
- A 48 kHz: 1–2 sueltos.
- Con bloque de 37 muestras, 1–2 bloques tarde en 7 s en Drone eterno y Glaciar (motor F).
- Ambos son anteriores a esta auditoría. **Propuesta:** optimizar la resíntesis de C exige tocar su DSP; necesita tu aprobación.

**Memoria: SUPERADA.**
- Instancia vacía: +0 MB.
- Sample analizado: +77 MB; motor F: +90 MB; LOOP: +85 MB.
- Al destruir la instancia se libera todo (−292 MB).
- Instancias creadas y destruidas en bucle: sin crecimiento (de −3 a +12 MB).
- Sesión de 10 min: 418 → 528 MB, liberados al cerrar.

**Latencia**
- El plugin declara al host 142 muestras (2,96 ms a 48 kHz): el sobremuestreo de fase lineal y el limitador de la etapa MASTER. El host las compensa.
- Los motores suenan desde la nota: A con latencia cero a 44,1/48/88,2/96 kHz y bloques de 16 a 1024; B-F con la primera muestra en 0,00–0,02 ms.
- **Esta auditoría no ha añadido latencia.** HostCheck sigue comprobando las 142 muestras.

## E. Compatibilidad

**Validator oficial de Steinberg** (VST3 SDK 3.8.1): **SUPERADA.** Normal 47/47, extensivo 537/537.

**pluginval 1.0.4, nivel 10: SUPERADA.** Cubre 44,1/48/96 kHz, bloques de 64 a 1024, automatización, estado, hilos y fuzz.

**Proyectos de versiones anteriores: SUPERADA, con X06 anotado.**
- 17 versiones, de la 0.7.1 a la 2.8.0, × 4 proyectos = 68 proyectos.
- 25 864 ajustes conservados, 0 cambiados, 0 perdidos.
- 65 suenan igual que en su versión.
- 2 dependían del tiempo de análisis y, esperando, suenan igual.
- 1 diferencia real: X06.

**Presets de fábrica:** los 350 cargan y suenan (ver C).

**Hosts reales**
- Ableton Live 12.4.3, con el binario de la auditoría instalado para probar (VST3 sha `320ae19b`; la 2.8.0 queda copiada en `backups/instalado_antes_auditoria_2026-12-08`):
  - **SUPERADA, la parte funcional:**
    - Reanima carga;
    - los dados de FX cambian Main, Bus 1 y Bus 2;
    - el interruptor FX se apaga y se enciende varias veces sin cierres;
    - CPU de Live 10-12 %.
  - **SUPERADA de oído:** no hay corte al apagar FX (X09). Lo comprobaste tú.
  - El cambio de escala de la ventana (125 % → 90 %) viene de tus dos monitores, no es un defecto.
  - **REQUIERE VALIDACIÓN AUDITIVA O EN HOST REAL:** la cola de STEP FX al exportar (X01) y Deshacer tras abrir un proyecto (X02).
  - Ese binario instalado no lleva aún los textos del tour (ver G).
- HostCheck, que carga el VST3 como lo hace un host: 25 PASS, 1 FAIL conocido.
  - El fallo: «al reabrir conserva el tamaño» da 1025 en vez de 1133.
  - Causa: la ventana se ajusta a propósito a la pantalla de este equipo, de 1280×720.
  - Es un comportamiento previsto, no un defecto.

**Formatos**
- VST3 Windows: SUPERADA.
- Standalone: compilado, sin pruebas específicas.
- AU y VST3 en macOS: **NO EJECUTABLE EN ESTE ENTORNO.** El .dmg se compila en GitHub Actions; no hay Mac aquí.

## F. Estabilidad

**Pruebas de estrés: SUPERADA.**
- Concurrencia de 300 s en Release y 15 min con ASan (ver B).
- Sesión larga de 10 min con cambios de preset cada 0,4 s.
- Redimensionado: 60 PASS, con el audio idéntico con y sin redimensionar y sin fugas.
- Prueba de resistencia (HostCheck «resistencia»). Simula una sesión real: cada 10 s de audio mueve el motor y 12 mandos al azar, cambia de frecuencia (44,1/48/96 kHz) y de bloque (32 a 1024), toca notas, pitch bend y controladores, y carga un sample nuevo cada 4 rondas de una lista de 80.
  - 60 min: 0 valores no válidos, peor bloque 60 %.
  - 300 min, 5 vueltas a la lista y 451 cargas:
    - memoria por vuelta 411 / 498 / 524 / 542 / 533 MB, que se estabiliza (**SUPERADA**);
    - 0 valores no válidos;
    - **FALLIDA** en tiempo, lo que llevó a X09.
  - Tras X09, tres pasadas con la misma semilla:
    - **210 min:** peor bloque 83 %, 0 valores no válidos. **SUPERADA.**
    - **300 min** (segunda batería, equipo libre): peor bloque 93 %, 0 valores no válidos. **SUPERADA** en tiempo.
      - En memoria, la comprobación automática marcó **FALLIDA** por 1,2 MB: la última vuelta subió 11,2 MB y el límite es 10. Por vuelta: 411 / 496 / 528 / 541 / 552 MB.
    - **600 min** (11 vueltas, 901 cargas), para aclarar la memoria. Por vuelta: 411 / 500 / 529 / 543 / 549 / 566 / 569 / 634 / 633 / 583 / 582 MB.
      - Sube mientras se llenan las cachés y luego **baja**: no es una fuga. La comprobación de memoria pasa. **SUPERADA.**
      - El peor bloque llegó al 108 %, pero corría a la vez que las compilaciones y la auditoría con ASan, con el equipo cargado.
    - El peor bloque sale siempre en la misma ronda difícil: motor A, Warp Tonos, LOOP Complex Pro, Circuito Denso, 96 kHz con bloque de 64.
      - Con el equipo libre da entre el 83 y el 93 %: cabe, pero con poco margen.
      - Es el mismo tipo de caso extremo que el motor C (ver D).

**Sanitizers**
- AddressSanitizer: **SUPERADA.** Pruebas sin ningún informe y RtCheck ALL PASSED. Auditoría completa con las esperas ampliadas: 730 PASS y 2 FAIL, los dos de tiempo: un bloque de Complex y otro de R3, que bajo ASan van de 2 a 5 veces más lentos.
  - Antes de X08 eran 9 fallos.
- Segunda pasada con ASan, sobre el binario con X09 y los textos del tour (`asan2_resumen.txt`): **0 errores de memoria** en todo.
  - Pruebas: 299 PASS y 6 FAIL. Son los mismos 6 de CPU que en la primera pasada.
  - RtCheck: 672 PASS y 0 FAIL.
  - Auditoría completa: 730 PASS y 2 FAIL, de tiempo.
  - FX apagado: el audio es válido. El tiempo se sale del margen, como era de esperar con ASan.
- UBSan, TSan y LSan: **NO EJECUTABLE EN ESTE ENTORNO.** MSVC no los tiene y no hay clang en el equipo. La concurrencia bajo ASan sustituye en parte a TSan.

**Bloqueos, cierres o problemas reproducibles:** ninguno en el plugin.
- La caída de ASan del principio era de las pruebas: dos ejecuciones compartían carpeta temporal (X05, corregido).
- Los 7 falsos fallos por esperas cortas bajo ASan también eran de las pruebas (X08, corregido).

## G. Interfaz y conectividad

- **Automatización → interfaz: SUPERADA.** 232 controles y 226 parámetros: el host mueve cada parámetro y su control lo muestra. 0 errores.
- **Interfaz → historial: SUPERADA.** 215 controles se deshacen y rehacen exactos, 0 mal.
- **Instantáneas de la interfaz: SUPERADA.** 271 PASS; con los textos del tour, 272 PASS y 0 FAIL.
- **Dados: SUPERADA.** OK.
- **CHD, ARP y tonalidad: SUPERADA.** 17, 17 y 34 PASS.
- **Problemas de conexión entre la interfaz y el DSP:** ninguno.
- **Errores visuales o funcionales:** ninguno nuevo. El tamaño al reabrir es un comportamiento previsto (ver E).
- **Uso a mano en Live:** dados de FX e interruptor FX probados en Live: **SUPERADA** (ver E). Arrastrar samples, menús y tours: **REQUIERE VALIDACIÓN EN HOST REAL.**

**Tour y guías «resucitar un alma» (tu encargo de hoy): hechos y probados, sin instalar.**
- Cada guía de pestaña, la guía rápida y la bienvenida llevan su lema en cursiva, encima del texto, con el color del nivel.
- Los lemas que elegiste:
  - SAMPLE: «Esto es el alma: el sonido que vas a traer de vuelta.»
  - EDICIÓN: «Preparar el cuerpo: lo que sobra se queda en la tumba.»
  - Motor: «El ritual: de qué forma vuelve a la vida.»
  - FILTRO: «Su carácter y su respiración.»
  - CHD: «Que vuelva a hablar: acordes y frases.»
  - MASTER: «El despertar: el último paso antes de que vuelva a la vida.»
- **Lemas que he añadido siguiendo el estilo, para que los revises:**
  - MATRIZ: «Su respiración: lo que se mueve y lo que mueve.»
  - FX: «Su aura: el espacio que la envuelve.»
  - STEP FX: «Su pulso: el ritmo al que late.»
  - Entrada de la guía rápida: «Vas a devolverle la vida a un sonido.»
  - Bienvenida: «Cada sample tiene un alma, y Reanima la trae de vuelta convertida en un instrumento.»
- **Prueba nueva: SUPERADA.** Recorre los 83 pasos de las 7 guías de pestaña, los 12 de la guía rápida y los de la bienvenida, y comprueba que el texto entra entero en su burbuja y dentro de la ventana.
- Revisadas las capturas: se leen bien y no tapan el control que explican.

## H. Correcciones

| ID | Problema | Causa raíz | Solución | Archivos | Prueba |
|---|---|---|---|---|---|
| X01 | Un render offline o una pista suspendida podía cortar los ecos y la reverb de STEP FX | `getTailLengthSeconds` no contaba STEP FX | Con STEP FX encendido, la cola declarada suma 20 s, como Delay/Reverb en FX | `PluginProcessor.cpp` | Audit historial, prueba nueva: con los FX sin Delay ni Reverb, la cola es 2,54 s con STEP FX apagado y 22,54 s encendido (con el código anterior, 2,54 s en los dos: habría fallado) |
| X02 | Abrir un proyecto sin sample conservaba el historial anterior, y Deshacer podía devolver el proyecto anterior | El historial no se reiniciaba en `setStateInformation` | Abrir un proyecto (no un preset) empieza el historial y fija la línea base | `PluginProcessor.cpp` | Audit historial: «Abrir un proyecto empieza el historial» (17/0 con la prueba de X01) |
| X03 | Variable muerta y nombre que tapaba a otro | Restos de cambios anteriores | `twoStep` quitado, `gap` renombrado | `PatternPresetsFx2.inc`, `PluginEditor.cpp` | /W4 + /analyze sin esos avisos; todas las baterías iguales |
| X04 | Cinco funciones sin uso | Restos de cambios anteriores | Quitadas | `SampleLibrary.cpp/.h`, `SampleBrowser.h`, `TonalAnalysis.cpp/.h`, `SynthEngine.cpp` | Compila y todas las baterías iguales |
| X05 | La auditoría con ASan se caía | Carpeta temporal fija compartida entre ejecuciones | Cada ejecución usa su propia carpeta temporal | `tests/Audit.cpp` | Auditoría Release y ASan a la vez sin interferir |
| X09 | Corte de audio al apagar FX: un bloque de hasta 6,6 ms | `silenceModules()` llamaba a `reset()` de todos los efectos creados alguna vez en todas las ranuras, en un solo bloque | Cada efecto anota si ha sonado desde su última limpieza: solo esos se vacían, y uno por bloque mientras FX está apagado (todos si se enciende antes) | `FxRack.h`, `FxRack.cpp` | Audit «fxapagado», prueba nueva: 6,6 → 0,38 ms con bloque de 0,67 ms; audio idéntico al bit (WAV comparado); resistencia 444 % → 83 % |
| X08 | 7 falsos fallos con ASan | Esperas al análisis de 6-12 s | Esperas de hasta 60 s, que acaban en cuanto termina el análisis | `tests/Audit.cpp` | Auditoría ASan: de 9 fallos a 2, los dos de tiempo de bloque; 0 errores de memoria |

**Pruebas nuevas añadidas:**
- concurrencia y historial de proyectos (`tests/Audit.cpp`);
- compatibilidad de proyectos y resistencia (`tests/HostCheck.cpp`);
- automatización e historial de la interfaz (`tests/UiSnapshot.cpp`).

**Estado de los cambios:** sin commit, encima de `6152d78`.
- Lo instalado para probar en Live (sha `320ae19b`) lleva todas las correcciones.
- Los textos del tour están compilados en `build/`, pero no instalados.

## I. Pendientes

**Pruebas no ejecutadas**
- macOS/AU: NO EJECUTABLE.
- UBSan, TSan y LSan: NO EJECUTABLE.
- ClickCheck con el cello: 139 de 350 presets. El resto está cubierto por el render completo de los 350 con el cello.

**Limitaciones del entorno**
- Compilador MSVC sin clang.
- Pantalla de 1280×720, que limita la prueba de tamaño.
- Sin Mac.
- Por control del equipo, en Live no se oye el audio. Lo que es de oído queda para ti.

**Necesitan escucha o validación manual**
- Hecho: has comprobado de oído en Live que no hay corte al apagar FX (X09).
- X07: escuchar los archivos `X07_*`.
- Una pasada en Live con un proyecto que use STEP FX con ecos: exportar y comprobar que la cola no se corta (X01).
- Abrir un proyecto y pulsar Deshacer: no debe volver al anterior (X02).
- Tour «resucitar un alma»:
  - leer los lemas añadidos (MATRIZ, FX, STEP FX y las dos entradas) antes de instalarlo;
  - falta la página de introducción del concepto en los manuales PDF.

**Mejoras que requieren tu aprobación**
1. **X07:** fundido de un grano al acabar el original en el motor A con Warp. Cambia el sonido del motor A; necesita un A/B.
2. **X06:**
   - limitar en el motor los fundidos de EDICIÓN a la región, como ya hace la página;
   - decidir si los proyectos anteriores a la 2.2.0 hacen que B-D ignoren las líneas, como entonces.
3. **Rendimiento:** optimizar la resíntesis del motor C para 88,2/96 kHz con bloques de 64 y muchas voces. Toca su DSP; habría que demostrar que el sonido es idéntico.
4. **Pruebas:** que HostCheck mida el tamaño al reabrir con una escala que quepa en la pantalla, para que no dé un falso fallo.
5. **Rendimiento:** la ronda más dura de la resistencia queda entre el 83 y el 93 % del tiempo del bloque con el equipo libre. Es el motor A con Warp Tonos, LOOP Complex Pro y Circuito Denso, a 96 kHz con bloque de 64. Cabe, pero con poco margen; darle más margen exige tocar el DSP.
6. **Pruebas:** que la resistencia compare la memoria de las últimas vueltas con una tolerancia proporcional, y no con 10 MB fijos. Con 5 vueltas, las cachés aún se están llenando.
