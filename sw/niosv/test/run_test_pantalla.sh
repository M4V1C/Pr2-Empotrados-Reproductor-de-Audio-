#!/usr/bin/env bash
# Pruebas en el PC de la pantalla VGA (pantalla.c, ui.c) y del remuestreo (remuestreo.c).
# Genera docs/verifica/pantalla_ejemplo.txt: lo que mostrara el monitor con datos de ejemplo.
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p build
gcc -std=c11 -O2 -Wall -Wextra -Werror test_pantalla.c -lm -o build/test_pantalla
./build/test_pantalla ../../../docs/verifica/pantalla_ejemplo.txt
