#!/usr/bin/env bash
# Verificacion aislada del remuestreador en hardware (hw/ip/remuestreo) con Icarus Verilog.
#   1. gen_remuestreo (C) genera entradas y salidas esperadas con el MISMO codigo del Nios
#      (sw/niosv/src/remuestreo.c) para 4 relaciones de frecuencia.
#   2. tb_remuestreo_core: nucleo Avalon-ST con valid/ready al azar (backpressure).
#   3. tb_remuestreo_mm: periferico Avalon-MM usado como lo usa el Nios.
# Uso: sim/run_remuestreo.sh   -> una linea RESULTADO por prueba y un resumen final.
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p build
gcc -std=c11 -O2 -Wall -Wextra -Werror -o build/gen_remuestreo gen_remuestreo.c ../sw/niosv/src/remuestreo.c
CASOS="44k:44100:48000:3000 16k:16000:32000:2000 baja:44100:32000:2000 x4:8000:32000:1000"
s=10
for c in $CASOS; do
    IFS=: read -r n fi fo ne <<<"$c"
    s=$((s + 1))
    build/gen_remuestreo "$fi" "$fo" "$ne" "$s" "build/rsm_$n"
done
iverilog -g2005 -Wall -o build/core.vvp ../hw/ip/remuestreo/remuestreo_core.v tb_remuestreo_core.v
iverilog -g2005 -Wall -o build/mm.vvp ../hw/ip/remuestreo/remuestreo_core.v \
    ../hw/ip/remuestreo/remuestreo_mm.v tb_remuestreo_mm.v
ok=0; total=0
for c in $CASOS; do
    n=${c%%:*}
    for p in "100 100" "60 40" "30 90"; do
        set -- $p
        l=$(vvp -n build/core.vvp +caso=build/rsm_$n +p_in=$1 +p_out=$2 | tee -a build/remuestreo.log | grep RESULTADO)
        echo "core  $n  p_in=$1 p_out=$2  $l"
        total=$((total + 1)); [[ $l == *OK* ]] && ok=$((ok + 1))
    done
    l=$(vvp -n build/mm.vvp +caso=build/rsm_$n | tee -a build/remuestreo.log | grep RESULTADO)
    echo "mm    $n                    $l"
    total=$((total + 1)); [[ $l == *OK* ]] && ok=$((ok + 1))
done
echo "== $ok de $total pruebas OK"
[ "$ok" -eq "$total" ]
