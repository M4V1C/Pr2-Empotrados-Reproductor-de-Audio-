#!/usr/bin/env bash
# Simula audio_dsp con la secuencia de accesos del programa final del Nios
# (sw/niosv/app/reproductor). Usa Icarus Verilog (sudo apt install iverilog).
#   sim/run_reproductor_dsp.sh   -> imprime RESULTADO: OK / FALLO
set -euo pipefail
cd "$(dirname "$0")"
iverilog -g2005 -o reproductor_dsp.vvp ../hw/ip/audio_dsp/fir_pbajo.v ../hw/ip/audio_dsp/ganancia.v \
    ../hw/ip/audio_dsp/time_7seg.v ../hw/ip/audio_dsp/audio_dsp.v tb_reproductor_dsp.v
vvp -n reproductor_dsp.vvp | tee reproductor_dsp.log | grep -E "FALLO|RESULTADO|espera"
