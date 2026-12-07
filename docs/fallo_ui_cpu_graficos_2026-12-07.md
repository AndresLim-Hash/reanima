# Fallo persistente de «UI» en las pruebas (07-12-2026)

## Qué pasaba
La prueba de la interfaz (`ReanimaSnapshot`, comprobación de gráficos en vivo) fallaba una revisión sí y otra no
con «los gráficos propios tardan más de 2 ms por fotograma».

## Por qué
1. **La prueba medía mal.** Medía tiempo de reloj, no de procesador. En reposo ya gastaba 1,73 ms de los 2 ms
   permitidos, así que en cuanto el ordenador hacía otra cosa (compilar, otra prueba) el reloj pasaba de 2 ms.
2. **ENV 2 gastaba de más.** Desde el ADSR en vivo (01-12) dibujaba en cada fotograma las cuatro letras A D S R y
   recalculaba los trazos discontinuos de las colas «fantasma» de cada nota.

## Arreglo
- `Source/Displays.cpp/.h`:
  - las letras A/D/S/R apagadas se dibujan una vez en la imagen fija; en cada fotograma solo se pinta la letra
    encendida;
  - el trazo discontinuo de cada cola se guarda y solo se rehace si cambia la nota, el tamaño o la imagen fija.
- `tests/UiLiveChecks.h`:
  - mide el tiempo de procesador del hilo (`GetThreadTimes`), no el reloj;
  - 360 fotogramas en vez de pocos;
  - el mensaje da también el reloj, el peor fotograma y el reparto por gráfico.

## Resultado
Con el ordenador cargado (Audit en marcha): 1,31 ms de procesador por fotograma (reloj 1,82 ms). Reparto:
3 LFO 1,24 ms; ENV 2 0,36 ms; Expresión 0,21 ms. «UI OK». Se ve igual: captura de FILTRO·MOD con las letras y la S
encendida.
