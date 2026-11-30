# Módulo de hardware propio: `remuestreo` (remuestreador por interpolación lineal)

Proyecto II CE-1113 — P2 (integración del SoC). Código en `hw/ip/remuestreo/`, verificación en
`sim/`, driver en `sw/niosv/src/remuestreo.c`. Instancia en el sistema: `remuestreo_0`, base
**0x0003_0140** del bus del Nios.

## 1. Qué hace y por qué existe

El códec WM8731, con el MCLK de 12,288 MHz que usamos, solo genera 8, 32 y 48 kHz. Las canciones
vienen a 8, 16 y 44,1 kHz. Hay que **convertir la frecuencia de muestreo** (16 → 32 kHz y
44,1 → 48 kHz) por interpolación lineal entre muestras vecinas.

Al principio esto se hacía en el Nios V/m. El perfilado (`docs/metricas/metricas.tex`, sección
"Perfilado del Nios V y partición del remuestreo") mostró que no alcanzaba: a 44,1 kHz la CPU de
audio llegaba al 94 %, la FIFO del códec se vaciaba 182 veces por segundo y la canción se oía con
ruido y más lenta. Hubo dos causas, y las dos se midieron:

1. El programa se compilaba sin optimizar (`-O0`). Pasar a `-O2` redujo la CPU 2,6×.
2. El Nios V/m es **RV32I, sin multiplicador**. Cada trama de salida necesita dos productos
   (uno por canal), que en software son rutinas de sumas y desplazamientos (`__mulsi3`). Aun con
   `-O2` la interpolación costaba unos 340 ciclos por trama, un tercio del presupuesto de 1041
   ciclos que hay a 48 kHz (50 MHz / 48 000).

En hardware los dos productos salen en el mismo ciclo, en dos bloques DSP de la Cyclone V. Con
el módulo, la CPU a 44,1 kHz sin filtro baja de **67 % a 35 %**, y con el filtro más caro
(pasa-banda) de 90 % a 59 %. Con SW7 se puede volver al remuestreo en software sin recompilar,
para comparar.

## 2. Algoritmo

La posición de la muestra de salida entre las dos últimas entradas, `x0` y `x1`, se lleva en una
**fase** en punto fijo **Q24**: el valor 1,0 es `1 << 24`, es decir una muestra de entrada.

```
mientras fase >= 1,0:   x0 ← x1;  x1 ← siguiente entrada;  fase ← fase − 1,0
salida:                 y = x0 + ((x1 − x0) · f) >> 8,   f = fase[23:16]   (fracción de 8 bits)
                        fase ← fase + paso,   paso = fs_entrada / fs_salida   (en Q24)
```

- **`paso`** es cuánto avanza la entrada por cada salida. Para 44,1 → 48 kHz es
  44100/48000 = 0,91875, que en Q24 es 15 414 067. Para 16 → 32 kHz es 0,5.
- **Ejemplo** (el del diagrama de tiempo): `x0 = 1000`, `x1 = 2000`, `fase = 0,919`, así que
  `f = 235` y `y = 1000 + (1000 · 235) >> 8 = 1917`.
- Al limpiar (`clear`) queda `x0 = x1 = 0` y `fase = 2,0`. Así las dos primeras entradas llenan
  `x0` y `x1` antes de producir la primera salida.
- L (`[15:0]`) y R (`[31:16]`) se interpolan por separado, con la misma fase.
- El resultado siempre está entre `x0` y `x1`, así que cabe en 16 bits **sin saturar**.

Es exactamente el algoritmo de `sw/niosv/src/remuestreo.c`. El hardware da los **mismos
resultados bit a bit**, y así se verifica (sección 6).

## 3. Arquitectura

Dos niveles, para poder reutilizar el núcleo:

```
            Avalon-MM (Nios)                       Avalon-ST                    Avalon-ST
  address, write, writedata ──► remuestreo_mm ──in_valid/in_data──► remuestreo_core ──out_valid/out_data──►
  read, readdata ◄────────────  (registros)   ◄──────in_ready─────   (fase, x0, x1,  ◄──────out_ready──────
                                                                       2 multiplicadores)
```

- **`remuestreo_core.v`** hace el trabajo. Sus entradas y salidas son flujos **Avalon-ST** con
  *handshake* `valid`/`ready`: hay transferencia en el flanco de reloj en que `valid` y `ready`
  valen 1 a la vez.
  - `in_ready = (fase >= 1,0)` y `out_valid = !in_ready`. Una sola comparación decide si el
    núcleo pide una entrada o entrega una salida, así que **nunca hace las dos cosas en el mismo
    ciclo**.
  - `out_data` es combinacional desde registros: es válido todo el ciclo en que `out_valid = 1`
    y no cambia mientras el consumidor no lo tome (`out_ready = 0`).
- **`remuestreo_mm.v`** (opción C1) traduce accesos a registros del Nios en ese protocolo:
  - escribir `ENTRADA` es `in_valid`;
  - leer `SALIDA` es `out_ready`;
  - `PASO` y `CTRL` son registros de configuración.

  Responde siempre en el mismo ciclo: `waitrequest = 0` y latencia de lectura 0.

Diagrama RTL que genera Quartus a partir del Verilog (`docs/img/quartus_rtl_remuestreo.png`):

![RTL de remuestreo_core](img/quartus_rtl_remuestreo.png)

Cómo se lee:
- `x1` y `x0` son los registros de muestras, con *clear* síncrono (`SCLR`).
- `fase[25..0]` está abajo. `Add5` suma `paso`. `Add4` resta 1,0 con un sumador de **solo
  3 bits**: en Q24 el 1,0 solo afecta los bits altos, y Quartus lo aprovechó.
- `LessThan0` es la comparación `fase < 1,0` que genera `in_ready` y `out_valid`.
- Arriba a la derecha, por canal: un restador de 18 bits (`x1 − x0`), un **multiplicador
  17 × 9** (`Mult0`, `Mult1`; son los 2 bloques DSP) y un sumador. El `>> 8` no gasta lógica:
  son cables que toman los bits altos del producto.

**Por qué el núcleo es Avalon-ST** (opciones C1 y C2): en C1 el Nios empuja cada entrada y lee
cada salida por registros. Funciona y bastó para cumplir, pero el Nios sigue moviendo los datos.
En la opción C2, que queda como trabajo futuro, **el mismo núcleo sin cambios** iría entre una
FIFO de entrada y la interfaz Avalon-ST de la IP de audio, y el códec pediría las salidas a su
ritmo (`out_ready`) sin pasar por el Nios.

## 4. Interfaces y mapa de registros

Puertos de `remuestreo_core`:

| Señal | Dir. | Ancho | Descripción |
|---|---|---|---|
| `clk`, `rst` | in | 1 | reloj de 50 MHz; reset síncrono, activo en alto |
| `clear` | in | 1 | pulso: `x0 = x1 = 0`, `fase = 2,0` |
| `paso` | in | 25 | `fs_in / fs_out` en Q24 (< 2,0) |
| `in_valid`, `in_data`, `in_ready` | in, in, out | 1, 32, 1 | flujo de entrada: `[15:0]` L, `[31:16]` R |
| `out_valid`, `out_data`, `out_ready` | out, out, in | 1, 32, 1 | flujo de salida |

Registros de `remuestreo_mm` (interfaz `avalon_slave`, 32 bits, 8 palabras; offset en bytes):

| Offset | Nombre | Acceso | Descripción |
|---|---|---|---|
| 0x00 | ID | RO | `0x52534D31` ("RSM1"): el Nios lo lee al arrancar para saber si el módulo existe |
| 0x04 | CTRL | WO | `[0]` CLEAR: `x0 = x1 = 0`, `fase = 2,0` y borra ERR |
| 0x08 | PASO | RW | `[24:0]` `fs_in / fs_out` en Q24; se escribe una vez por canción |
| 0x0C | ENTRADA | WO | escribir entrega una trama de entrada al núcleo |
| 0x10 | SALIDA | RO | leer devuelve la trama interpolada y avanza la fase |
| 0x14 | ESTADO | RO | `[0]` NECESITA (`in_ready`), `[1]` LISTA (`out_valid`), `[2]` ERR |

**ERR** se enciende y se queda en 1 (pegajoso) si se viola el protocolo: escribir `ENTRADA`
cuando el núcleo no la necesitaba, o leer `SALIDA` cuando no había salida lista. Con el uso
correcto nunca se enciende. Sirve para depurar y para que el testbench lo compruebe.

## 5. Uso desde el Nios

El driver lleva **su propia copia de la fase**, que solo necesita sumas. Así sabe cuántas
entradas escribir antes de cada lectura sin tener que leer ESTADO, lo que ahorra un acceso al bus
por trama (`sw/niosv/src/remuestreo.c`):

```c
if (r->hw) {
    while (r->fase >= UNO) {            /* el núcleo necesita entradas */
        r->fase -= UNO;
        r->hw[RSM_ENTRADA] = fuente(ctx);
    }
    r->fase += r->paso;
    return r->hw[RSM_SALIDA];           /* salida interpolada por el hardware */
}
```

Al cambiar de canción, `rem_init()` escribe `PASO` y `CTRL = 1`. El programa principal decide al
arrancar si usa el hardware, comprobando el registro ID, y lo cambia en caliente con SW7.

## 6. Diagramas de tiempo

Generados con Icarus Verilog desde el RTL real (`sim/run_ondas_remuestreo.sh`).

**Núcleo, 44,1 → 48 kHz**, entrada en rampa (1000, 2000, 3000, …) y `valid`/`ready` encendidos y
apagados a propósito para mostrar la contrapresión:

![Diagrama de tiempo de remuestreo_core](img/onda_remuestreo_core.png)

- **Ciclos 0–1:** tras el reset, `fase = 2,0` y `in_ready = 1`. Entran 1000 y 2000; la fase
  baja a 1,0 y luego a 0,0.
- **Ciclo 2:** `fase < 1`, así que `in_ready` baja y `out_valid` sube. Sale `y = 1000` (`f = 0`).
- **Ciclo 3:** la fase es 0,919 y sale 1917, la interpolación entre 1000 y 2000.
- **Ciclo 5:** `out_valid = 1` pero `out_ready = 0`. El consumidor no está listo, y el núcleo
  **retiene** 2835 sin avanzar la fase hasta el ciclo 6, cuando sí se transfiere. Es el
  comportamiento que exige Avalon-ST.
- `in_ready` y `out_valid` son siempre complementarios. Las salidas suben de forma lineal
  (≈ 918 por paso, es decir 1000 · 0,91875): en promedio salen 48000/44100 ≈ 1,088 salidas por cada entrada.

**Periférico Avalon-MM**, con la secuencia exacta que hace el driver del Nios:

![Diagrama de tiempo de remuestreo_mm](img/onda_remuestreo_mm.png)

- `PASO = 0,91875`, después `CLEAR` (fase 2,0), y dos escrituras a `ENTRADA` porque la fase es ≥ 1.
- Cada lectura de `SALIDA` devuelve el dato **en el mismo ciclo** (latencia 0, sin
  `waitrequest`) y avanza la fase. El ciclo 5 es un ciclo libre del Nios: no pasa nada.
- Las salidas (1000, 1917, 2835, 3753) son las mismas que en el diagrama del núcleo y que
  produce el código en C.
- La lectura final de ESTADO da `0b001`: necesita entrada, no hay salida pendiente y **ERR = 0**,
  es decir, el protocolo se respetó en toda la secuencia.

## 7. Verificación aislada (antes de integrar)

`sim/run_remuestreo.sh` (Icarus Verilog). Resultado guardado en `docs/verifica/tb_remuestreo.txt`.

1. **Modelo de referencia:** `sim/gen_remuestreo.c` usa **el mismo** `remuestreo.c` del Nios
   para generar entradas y salidas esperadas en 4 relaciones de frecuencia: 44,1→48, 16→32,
   44,1→32 (bajar la frecuencia) y 8→32 (×4). Los estímulos combinan valores aleatorios,
   escalones de escala completa (±32767, el peor caso del restador), rampas y señal pequeña.
2. **`tb_remuestreo_core.v`:** el núcleo con `in_valid` y `out_ready` activados al azar, con
   tres perfiles de tráfico (100/100, 60/40 y 30/90 %). Compara cada salida bit a bit y además
   comprueba que:
   - `out_data` no cambia mientras espera;
   - `in_ready` y `out_valid` son siempre complementarios.
3. **`tb_remuestreo_mm.v`:** el periférico usado como lo usa el Nios, con ciclos libres al azar.
   Comprueba ID, lectura de PASO, que ERR quede en 0 y un CLEAR a mitad de canción.

**Resultado: 16 de 16 pruebas OK, 0 diferencias bit a bit.**

**Pruebas de mutación.** Se introdujeron errores a propósito en el RTL para comprobar que el
testbench sí los detecta: un testbench que nunca falla no demuestra nada.

| Mutante | Errores detectados |
|---|---|
| M1: corrimiento de la fracción `>>> 7` en lugar de `>>> 8` | 9692 |
| M2: la fase pierde 1 LSB al consumir una entrada | 490 |
| M3: bits de fracción equivocados (`fase[22:15]`) | 9674 |
| M4: el corrimiento `x0 ← x1` roto | 12 708 |
| M5: `>>>` (aritmético) cambiado por `>>` (lógico) | 0: **equivalente** |
| M6: el canal R usa los datos de L | 11 938 |

M5 sobrevive porque no cambia el comportamiento. Los dos corrimientos solo difieren en los bits
`[25:18]` del producto, y la suma se trunca a 18 bits, así que esos bits se descartan de todos
modos. M2 muestra la sensibilidad de la prueba: un error de una parte en 16 millones en la fase
produce 490 muestras distintas.

## 8. Resultados en el sistema

| Métrica | Valor | Fuente |
|---|---|---|
| Lógica | 91,4 ALMs (núcleo 69,5 + adaptador 21,9), 116 registros | Fitter, por entidad |
| DSP / memoria | 2 bloques DSP / 0 bits | Fitter |
| Potencia | 2,2 mW (0,3 % de la FPGA) | PowerPlay, estimación oficial |
| Tiempos | dentro de `CLOCK_50` (Fmax del sistema 79,9 MHz) | Timing Analyzer |
| CPU del Nios a 44,1 kHz (sin filtro / pasa-banda) | 67 → **35 %** / 90 → **59 %** | medido en la placa (SW7) |
| Calidad | 0 underruns, FIFO del códec nunca vacía en 83 min | prueba de estabilidad |

Por 91 ALMs y 2 mW, el módulo devolvió al Nios un tercio de su tiempo a 48 kHz. Eso permite usar
el filtro más caro a 44,1 kHz sin ruido.

## 9. Limitaciones

- `paso < 2,0`, es decir `fs_salida > fs_entrada / 2`. En el reproductor solo se sube la
  frecuencia, y la prueba de 44,1 → 32 kHz confirma que bajarla dentro de ese límite también
  funciona.
- La interpolación lineal no filtra imágenes espectrales. Para voz y música a 44,1 → 48 kHz no
  es audible. Un remuestreador polifásico sería más fiel, pero necesitaría mucho más hardware.
- En C1 el Nios sigue moviendo cada trama por el bus. C2, con el mismo núcleo entre FIFOs, lo
  eliminaría.
