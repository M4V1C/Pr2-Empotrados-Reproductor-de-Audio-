#!/usr/bin/env bash
# Diagramas de tiempo del remuestreador (docs/img/onda_remuestreo_core.png y _mm.png).
#   tb_onda_remuestreo_core.v: 44,1 -> 48 kHz, entrada en rampa, valid/ready intermitentes.
#   tb_onda_remuestreo_mm.v:   la secuencia de registros que usa el driver del Nios.
# Cada testbench escribe un CSV (un renglon por ciclo) y plot_ondas_remuestreo.py lo dibuja.
# Requiere iverilog y python3 con matplotlib. Uso: sim/run_ondas_remuestreo.sh
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p build
iverilog -g2005 -Wall -o build/onda_core.vvp ../hw/ip/remuestreo/remuestreo_core.v tb_onda_remuestreo_core.v
iverilog -g2005 -Wall -o build/onda_mm.vvp ../hw/ip/remuestreo/remuestreo_core.v \
    ../hw/ip/remuestreo/remuestreo_mm.v tb_onda_remuestreo_mm.v
vvp -n build/onda_core.vvp
vvp -n build/onda_mm.vvp
python3 plot_ondas_remuestreo.py
