# Presets: «Con sample» o «Solo ajustes» (06-12-2026)

Sin instalar ni guardar en git.

## Qué había antes

- **Presets de fábrica:** plantillas. Cambian el sonido pero dejan el sample cargado.
- **Presets del usuario** (mARC ONE, mARC TWO…): guardaban el estado entero, con el sample dentro.
  - Al cargarlos, el sample se cambiaba siempre por el guardado.
  - No había forma de guardar un sonido para usarlo con otro sample.

## Qué hay ahora

### Guardar

El diálogo «Guardar preset» tiene un desplegable **«Qué guarda»**. Recuerda la última elección.

| Opción | Qué lleva el archivo | Al cargarlo |
|---|---|---|
| **Con el sample: el sonido completo** | todos los ajustes; el audio del sample dentro (FLAC 24 bits); su ruta; su huella | vuelve ese sample y suena exactamente igual que al guardarlo |
| **Solo ajustes: para usarlo con otros samples** | todos los ajustes, sin nada del sample | el sample cargado se queda; se aplica el resto (motor, filtro, envolventes, matriz, efectos, MASTER…) |

**Qué se considera «del sample»** (un preset «Solo ajustes» no lo toca):
- inicio y final;
- puntos de LOOP;
- inicio de SLICE;
- compases y BPM del loop;
- golpes editados;
- orden y marcas de los slices.

**En el menú**, los presets con sample llevan «· con sample» detrás del nombre.

### Presets antiguos

Tus presets de antes (mARC ONE, mARC TWO) llevan el sample dentro, así que se tratan como «con sample». Siguen cargando igual
que siempre.

### Si falta el sample

Esto pasa cuando el preset solo tiene la ruta del sample, sin audio dentro, y el archivo ya no está. Se hace lo siguiente:

1. El sample que tenías cargado **se queda**.
2. Se aplican los ajustes del preset.
3. Aparece un aviso: «Falta el sample del preset», con tres botones:
   - **Buscarlo en mis bibliotecas.** Busca en segundo plano en la carpeta original y en las bibliotecas del explorador
     (Live, Splice, las añadidas). Busca un archivo con el mismo nombre y comprueba que su audio tiene la misma huella.
   - **Elegir el archivo…** Si el audio elegido no tiene la misma huella, lo avisa antes de usarlo: el preset no sonaría como
     se guardó.
   - **Seguir así.**

Los presets que guarda Reanima con sample llevan siempre el audio dentro, así que este caso solo aparece con presets editados
o hechos a mano.

## Fallo encontrado y corregido: el audio guardado no volvía exacto

Al medir la ida y vuelta, un loop en LOOP sonaba distinto tras guardar y volver a abrir:
- −79,5 dB en total;
- −82,8 dB desde los 50 ms.

Inaudible, pero no era el mismo sonido.

**La causa estaba en cómo se guardaba el sample**, tanto en los presets como en los proyectos:
- JUCE pasaba las muestras a 24 bits truncando con una escala y las leía con otra.
- Cada muestra positiva volvía un escalón de 24 bits más baja (−138 dB).
- En LOOP, ese escalón movía un pelo los cortes detectados.

**Corrección** (`encodeAudio`):
- cada muestra se redondea a su escalón de 24 bits y se escribe como entero;
- un sample de 16 o 24 bits vuelve ahora **bit a bit**: error máximo 0.

**Compatibilidad:** el formato es el mismo (`escala:FLAC`). Los proyectos y presets antiguos se leen igual que antes. Los que
se guarden a partir de ahora vuelven exactos.

## Pruebas (`ReanimaAudit presets`, también en la batería general)

| Comprobación | Resultado |
|---|---|
| Guardar los dos tipos; el «con sample» lleva el audio dentro | PASA |
| «Solo ajustes» sobre otra instancia con otro sample: el sample y su inicio se quedan; motor, filtro, matriz y efectos se aplican | PASA |
| «Con sample» en otra instancia con otro sample: vuelve el sample guardado y suena igual | PASA, −218 dB |
| Un preset de antes cuenta como «con sample» | PASA |
| Sample desaparecido: aviso, el sample cargado se queda, se aplican los ajustes | PASA |
| Sample encontrado (misma huella): el preset suena con él | PASA |
| Ida y vuelta en los 6 motores (A–F) y un loop de batería en LOOP | PASA: A–F entre −215 y −217 dB; loop −229 dB, igual que tocarlo dos veces sin preset |
| Codificar y decodificar el loop | error 0 (antes 1,19·10⁻⁷) |

**Regresión** (06-12, con todos los cambios sin guardar de la auditoría integral):

| Batería | Resultado |
|---|---|
| ReanimaTests | todos pasan |
| ReanimaAudit (completo) | 675 comprobaciones, 0 fallos |
| ReanimaSnapshot (interfaz) | 252 comprobaciones, 0 fallos |

Registros: `docs/auditoria_integral_2026-12-01/logs/presets_*.txt`.

## Falta

- Probar los diálogos en Live: guardar los dos tipos, cargar, y simular un sample movido.
