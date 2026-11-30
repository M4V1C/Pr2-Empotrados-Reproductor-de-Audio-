# remuestreo: remuestreador por interpolación lineal en hardware

Convierte la frecuencia de muestreo de las canciones a la del códec WM8731 (que con MCLK de
12,288 MHz solo genera 8, 32 y 48 kHz): 16 → 32 kHz y 44,1 → 48 kHz. Es la versión en HDL de
`sw/niosv/src/remuestreo.c` y da los mismos resultados bit a bit.

**Por qué está en hardware.** El Nios V/m es RV32I (sin multiplicador): los dos productos por
trama costaban ~340 ciclos aun con `-O2` (de 1041 disponibles a 48 kHz); con `-O0` el Nios llegaba al 94 % de CPU sin alcanzar el tiempo
real (ruido y canción lenta). Medición y alternativas: `docs/metricas/metricas.tex`, sección
"Perfilado del Nios V y partición del remuestreo".

Documento completo del módulo (algoritmo, arquitectura, registros, diagramas de tiempo,
verificación y resultados): [`docs/modulo-remuestreo.md`](../../../docs/modulo-remuestreo.md).

## Archivos

| Archivo | Qué es |
|---|---|
| `remuestreo_core.v` | Núcleo: fase Q24, registros x0/x1 y 2 multiplicadores 17×9. Entrada y salida **Avalon-ST** (`valid`/`ready`). |
| `remuestreo_mm.v` | Opción C1: envuelve al núcleo con registros **Avalon-MM** para el Nios. |
| `remuestreo_mm_hw.tcl` | Componente de Platform Designer (`remuestreo_mm`), instancia `remuestreo_0` en 0x30140. |

El núcleo tiene interfaces Avalon-ST para poder reutilizarlo sin cambios en la opción C2: entre
una FIFO de entrada y la interfaz Avalon-ST de la IP de audio, sin pasar por el Nios.

## Registros de `remuestreo_mm` (offset en bytes)

| Offset | Nombre | Acceso | Descripción |
|---|---|---|---|
| 0x00 | ID | RO | 0x52534D31 ("RSM1") |
| 0x04 | CTRL | WO | [0] CLEAR: x0 = x1 = 0, fase = 2,0, borra ERR |
| 0x08 | PASO | RW | [24:0] fs_entrada / fs_salida en Q24 |
| 0x0C | ENTRADA | WO | trama de entrada ([15:0] L, [31:16] R) |
| 0x10 | SALIDA | RO | trama interpolada; leer avanza la fase |
| 0x14 | ESTADO | RO | [0] NECESITA, [1] LISTA, [2] ERR (protocolo violado) |

El Nios lleva su propia copia de la fase (solo sumas) para saber cuántas entradas escribir
antes de cada lectura, sin leer ESTADO.

## Verificación aislada

`sim/run_remuestreo.sh` (Icarus Verilog): genera vectores con el código C del Nios
(`sim/gen_remuestreo.c`) para 44,1→48, 16→32, 44,1→32 y 8→32 kHz (aleatorio, escalones de
escala completa, rampas, señal pequeña) y compara:

* `tb_remuestreo_core.v`: el núcleo con `valid`/`ready` encendidos al azar (backpressure),
  además de comprobar que `out_data` no cambia mientras espera y que `in_ready`/`out_valid`
  son complementarios. 3 perfiles de tráfico por caso.
* `tb_remuestreo_mm.v`: el periférico usado como lo usa el Nios, con ciclos libres al azar;
  comprueba también ID, PASO, ERR y CLEAR a mitad de una canción.

Resultado: 16 de 16 pruebas OK, 0 diferencias bit a bit.
