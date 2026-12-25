#!/bin/bash
# The tests of Reanima on a Mac of the user. Everything it writes stays in this folder: the programs get a home folder of their own, so the
# settings, presets and log of a Reanima installed here are not touched. No sound through the speakers.
cd "$(dirname "$0")" || exit 1
H="$PWD"; OUT="$H/Resultados"; mkdir -p "$OUT"; E="$H/programas/ReanimaEstres"; PV="$H/programas/pluginval.app/Contents/MacOS/pluginval"
xattr -dr com.apple.quarantine "$H/programas" 2>/dev/null; chmod +x "$E" "$PV"
print_real() { find "$HOME/Library/Application Support/Reanima" "$HOME/Library/Reanima" -type f -exec stat -f '%z %m' {} + 2>/dev/null | shasum; }
BEFORE=$(print_real)
{ sw_vers; uname -m; sysctl -n machdep.cpu.brand_string; sysctl -n hw.ncpu; date '+empieza %d-%m-%Y %H:%M'; lipo -info "$E"; } > "$OUT/sistema.txt" 2>&1
caffeinate -i -w $$ &
one() { # <name> <seconds> <program> <arguments>
  local n=$1 limit=$2 t p; shift 2; t=$(date +%s); mkdir -p "$H/Temporal/$n/tmp" "$H/Temporal/$n/Library/Application Support" "$H/Temporal/$n/Documents" "$H/Temporal/$n/Music"
  HOME="$H/Temporal/$n" CFFIXED_USER_HOME="$H/Temporal/$n" TMPDIR="$H/Temporal/$n/tmp" nice -n 5 "$@" > "$OUT/$n.txt" 2>&1 & p=$!
  while kill -0 $p 2>/dev/null; do sleep 1; if [ $(( $(date +%s) - t )) -gt "$limit" ]; then sample $p 3 -file "$OUT/${n}_parado.txt" > /dev/null 2>&1; kill -9 $p; fi; done
  wait $p; echo "$n salida=$? segundos=$(( $(date +%s) - t ))" >> "$OUT/resumen.txt"; echo "  hecho: $n"
}
LIST=(${REANIMA_PAQUETE_LISTA:-M03 M25 M01 M24 M33 M29 M02 CARGA M13 M16 M28 M15 M20 M26 M17 M04 M11 M32 MOTORES M34 M08 M19 M14 M27 M23 M21 M18 M22 M12 MODOS WARPX PREVIA BUSES RETARDOS})
MOST=$(( $(sysctl -n hw.ncpu) / 2 )); [ $MOST -gt 5 ] && MOST=5; [ $MOST -lt 2 ] && MOST=2
echo "Pruebas de Reanima, de $MOST en $MOST. Alrededor de una hora. Puedes usar el Mac; no lo apagues ni cierres la tapa."
echo "Se abrira alguna ventana de Reanima sola: es normal, dejala."
: > "$OUT/resumen.txt"
wait_room() { while [ "$(jobs -rp | wc -l)" -gt "$MOST" ]; do sleep 1; done; }     # (one of them is caffeinate)
for m in "${LIST[@]}"; do wait_room; one "mod_$m" 5400 "$E" modulo "$m" & done
if [ -z "$REANIMA_PAQUETE_LISTA" ]; then
  for s in 7 8 9; do wait_room; one "rt_$s" 1800 "$E" rt 240 $s & done
  for s in 21 22; do wait_room; one "caos_$s" 3600 "$E" caos $s 12 & done
fi
while [ "$(jobs -rp | wc -l)" -gt 1 ]; do sleep 1; done
# the validators, on the Reanima installed here: with the real home folder, for that is where the system looks for it
AU="/Library/Audio/Plug-Ins/Components/Reanima.component"; VST="/Library/Audio/Plug-Ins/VST3/Blackpanda/Reanima.vst3"
if [ -z "$REANIMA_PAQUETE_LISTA" ] && [ -d "$AU" ]; then
  echo "Validadores de Apple y pluginval, uno detras de otro"
  auval -strict -v aumu Rnm1 Bpnd > "$OUT/auval.txt" 2>&1; echo "auval salida=$?" >> "$OUT/resumen.txt"
  for s in 1 2 3 4 5 6 7 8 9 10; do for f in "$AU" "$VST"; do
    k=$(basename "$f" | sed 's/.*\.//'); "$PV" --strictness-level 10 --random-seed $s --timeout-ms 900000 --verbose --validate "$f" > "$OUT/pluginval_${k}_$s.txt" 2>&1; echo "pluginval_${k}_$s salida=$?" >> "$OUT/resumen.txt"
  done; done
else echo "validadores: no, Reanima no esta instalado" >> "$OUT/resumen.txt"; fi
[ "$(print_real)" = "$BEFORE" ] && T=intactos || T="HAN CAMBIADO (los validadores usan el Reanima instalado; o lo has usado mientras tanto)"
{ date '+acaba %d-%m-%Y %H:%M'; echo "datos reales de Reanima en este Mac: $T"; } >> "$OUT/sistema.txt"
mkdir -p "$OUT/cierres"; find "$HOME/Library/Logs/DiagnosticReports" -newer "$E" \( -name 'ReanimaEstres*' -o -name 'pluginval*' \) -exec cp {} "$OUT/cierres/" \; 2>/dev/null
rm -f Resultados_Reanima_Mac.zip; zip -qr Resultados_Reanima_Mac.zip Resultados
echo; echo "TERMINADO. Copia Resultados_Reanima_Mac.zip al ordenador de siempre. El resto de la carpeta se puede borrar."
