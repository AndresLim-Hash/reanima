# Válvula del MASTER: tercer circuito «Denso» (06-12-2026)

Sin instalar ni guardar en git. Escucha: `release/escucha_valvula_denso_2026-12-06/` (LEEME.txt).
Medidas: `valvula_medidas.py` (en la carpeta temporal de la sesión), con ReanimaMasterLab.

## Qué es

Inspirado en la idea de la Black Box HG-2: etapas en serie y una vía saturada en paralelo.

**En serie:**
- un triodo asimétrico, que da armónicos pares (peso);
- seguido de una etapa tipo pentodo de recorte suave, que da armónicos impares (densidad).
- Las dos tienen ganancia 1 en señal pequeña.
- **Amount** empuja las dos.
- **Character** mueve la asimetría del triodo y cuánto se suaviza lo que añade arriba (como en Suave e Intenso).

**En paralelo:** una copia de la entrada pasa por el **Color**, se satura mucho más fuerte y se suma por debajo de la serie.
- **Graves:** por debajo de unos 250 Hz.
- **Plano:** toda la señal.
- **Agudos:** por encima de unos 3 kHz, como el «Air» de la HG-2.

Como la vía paralela se aplana, lo fuerte gana poco y lo flojo gana más: más densidad y la cola más arriba. Su parte alta se
suaviza por encima de 12 kHz.

**Nivel:** sigue lo que entra durante unos 300 ms (como Intenso), así que los tres circuitos se comparan a la misma sonoridad.

**Output** sigue siendo una ganancia lineal después del circuito: no cambia la saturación.

## Interfaz

- El selector **Circuito** del MASTER tiene tres opciones: Suave / Intenso / Denso.
- Al lado, el selector nuevo **Color** (Graves / Plano / Agudos). Solo actúa en Denso; por defecto, Plano.

## Compatibilidad

| Caso | Qué pasa |
|---|---|
| Suave e Intenso | **Bit a bit iguales que en 2.2.0**, comprobado con un tono doble y Amount 20, 60 y 100: diferencia máxima 0 |
| Proyectos y presets | Guardan el número del circuito: Suave e Intenso siguen siendo los mismos |
| Automatización del selector Circuito en el DAW | Al pasar de 2 a 3 opciones, el valor normalizado de Intenso pasa de 1 a 0,5. Una automatización ya escrita de ese selector podría ir a Denso |

## Medidas (48 kHz, tono a −6 dB del medidor, limitador apagado)

| Circuito | Amount | THD 100 Hz | H2 / H3 | Nivel frente a la entrada |
|---|---|---|---|---|
| Suave | 70 % | −27,4 dB | −27 / −46 | −4,01 dB |
| Intenso | 70 % | −15,9 dB | −28 / −17 | −4,08 dB |
| Denso Plano | 70 % | −17,9 dB | −20 / −23 | −4,01 dB |
| Denso Graves | 70 % | −18,9 dB | −19 / −31 | −4,01 dB |
| Denso Agudos | 70 % | −17,8 dB | −18 / −28 | −4,04 dB |

**Carácter:** Denso queda entre Suave e Intenso. Reparte más igual el 2.º y el 3.er armónico: el «peso» del triodo y la
«densidad» del pentodo a la vez.

**Nivel:** con un tono, los cinco quedan a menos de 0,1 dB entre sí.

**Aliasing** (tono de 9 kHz, Amount 100 %, todo lo que no es armónico):

| Circuito | Aliasing |
|---|---|
| Suave | −88 dB |
| Intenso | −63 dB |
| Denso Plano | −65 dB |
| Denso Agudos | −66 dB |

La primera versión de Denso daba −55 dB. Se corrigió con una saturación paralela menos extrema y suavizada por encima de
12 kHz.

**Densidad** (un golpe y una cola 24,4 dB más baja, Amount 70 %): cuánto queda la cola por debajo del golpe.

| Circuito | Cola bajo el golpe |
|---|---|
| Suave | −24,3 dB |
| Intenso | −19,8 dB |
| Denso Plano | −22,4 dB |
| Denso Graves | −23,1 dB |

**CPU** (48 kHz, bloque de 64, % de un núcleo):

| Ajuste | CPU |
|---|---|
| Válvula apagada | 1,19 % |
| Suave | 1,83 % |
| Intenso | 3,27 % |
| Denso | 2,83 % |

**Material real con el limitador actuando** (el pluck): Denso suena 2,5–3 dB más fuerte, porque al redondear los picos el
limitador recorta menos. En la escucha está igualado.

## Pruebas

Ver «Batería» abajo.

## Falta

Tu escucha: si Denso tiene el carácter que buscas, y cuál de los colores.
