# Efecto Phase Distortion (06-12-2026)

Sin instalar ni guardar en git. Escucha: `release/escucha_phase_distortion_2026-12-06/` (LEEME.txt).
Medidas con `ReanimaAudit fx 17 <entrada> <salida> k=valor…` (modo nuevo: un archivo por un efecto) y `pd_medidas.py`.

## Qué es

Un efecto nuevo en la lista de FX, el último: **Phase Distortion**. Tiene dos modos en el mismo módulo:

| Modo | Inspirado en | Qué hace | Mandos propios |
|---|---|---|---|
| **Auto-PM** | Phase Distortion de Kilohearts | La señal mueve su propia fase, más donde es más fuerte. Da brillo y mordida que siguen a la nota. | Tono (filtro de lo que mueve la fase), Normalizar (el mismo efecto en lo suave y en lo fuerte), Asimetría (armónicos pares) |
| **Retardo modulado** | Phase Distortion de Logic | Un retardo corto cuyo tiempo sigue a la señal filtrada: un roce más oscuro | Corte, Resonancia, Intensidad (ms) |

**Comunes a los dos modos:**
- **Drive**.
- **Estéreo**: cada lado mueve también la fase del otro.
- El **Mix** de la ranura.

**Técnica:**
- Línea de retardo con lectura cúbica (Hermite).
- Sobremuestreo ×8 a 44,1/48 kHz y ×4 por encima de 60 kHz.
- La señal seca pasa por los mismos filtros y el mismo retardo fijo, así que Mix mezcla en fase.

**Ayuda:** el efecto y sus mandos tienen textos de ayuda.

## Medidas (48 kHz, tono de 220 Hz a −6 dB)

| Prueba | Resultado |
|---|---|
| Drive 0: mojado frente a seco | idéntico (−300 dB): Mix no hace filtro de peine |
| Auto-PM, Drive 0,2 / 0,5 / 1,0 | armónicos −35 / −19 / −4 dB (sobre todo el 2.º); nivel 0 / −0,1 / −1,2 dB |
| Retardo modulado, Drive 0,2 / 0,5 / 1,0 | armónicos −18 / −9 / −0,5 dB; nivel −0,1 / −0,8 / −2,1 dB |
| Normalizar encendido | los mismos armónicos a −6 y a −26 dB (−15,4 / −15,4) |
| Normalizar apagado | −16,3 / −36,5 dB: el efecto sigue al volumen |
| Aliasing con un tono de 7 kHz y Drive al máximo | Retardo modulado −63 dB. Auto-PM −49 dB, con Tono abierto del todo: a ese extremo, la modulación de fase de un agudo es así de ancha por naturaleza. Tono (por defecto 5 kHz) la limita. |
| CPU (48 kHz, bloque de 64) | 2,8–3,0 % de media; el peor bloque, 8,5 % |

**Primera versión, corregida tras medir:**
- Auto-PM era demasiado sutil: −27 dB al máximo. Ahora llega a −4 dB, con un recorrido más fino al principio (Drive al
  cuadrado).
- El aliasing del Retardo modulado era de −55 dB. Ahora es −63 dB, con el sobremuestreo ×8.

## Pruebas

Ver «Batería» abajo. Las pruebas generales del Audit recorren cada tipo de efecto, este también:
- sin reservas de memoria en el audio;
- sin valores no numéricos;
- todos los mandos con ayuda.

## Corrección posterior: Mix a 0

El Audit encontró un fallo. Para que Mix mezcle en fase, la señal seca se retrasa lo mismo que la procesada:
unos 5 ms (el centro de Auto-PM). Por eso, con Mix a 0, salía la señal seca retrasada.

Ahora, con Mix a 0, pasa la señal tal cual, sin ese retraso. Al subir o bajar Mix desde 0 hay un fundido de un
bloque. Con Mix por encima de 0 no cambia nada.

## Falta

- Tu escucha.
- Ponerlo en algún preset, si te gusta.
