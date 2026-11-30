# Interfaz HPS ↔ Nios V (issue A-07)

**Estado:** el protocolo está **implementado, integrado y probado en la placa**. En simulación
en el PC pasa 100 verificaciones (versión 2, con metadatos), y la parte del Nios compila para
RV32I sin dependencias. En el sistema final corrió 83 min seguidos con 0 underruns
(`docs/metricas/metricas.tex`). Las preguntas que estaban abiertas quedaron respondidas en la
[sección 9](#9-decisiones-tomadas-antes-preguntas-abiertas).

## 1. Objetivo

El HPS (Linux) lee la SD y entiende el sistema de archivos. El Nios V alimenta el códec de
audio y los filtros en tiempo real. Hace falta un canal entre ambos que:

- entregue las muestras sin cortes aunque Linux se retrase unas decenas de ms,
- permita al HPS ordenar play, pausa, stop y cargar una canción nueva,
- permita al HPS saber el estado (reproduciendo, terminó, filtro activo) y enterarse de los botones,
- **no use cerrojos** entre dos procesadores que no comparten caché ni sistema operativo.

## 2. Reparto de responsabilidades

| HPS (Linux) = el cerebro | Nios V (bare-metal) = el motor de audio |
|---|---|
| Lista de reproducción y estado (reproduciendo, pausa, stop) | Lazo de audio al ritmo del códec |
| Siguiente, anterior, avance automático al terminar | Filtros por software y `audio_dsp` (FIR en hardware) |
| Lectura de la SD y metadatos | Switches de filtro y ADC del volumen |
| Llenar el buffer de muestras | **ISR de botones**: publica eventos, no decide |
| Mostrar la información de la canción | Contador de tiempo MM:SS (7-seg) |

Los botones los atiende el **Nios** con una interrupción de PIO y los entrega al HPS como
*eventos*; el HPS decide qué hacer. Así no hace falta montar interrupciones en Linux (UIO y
device tree) y la latencia sigue muy por debajo de 200 ms.

## 3. Alternativas consideradas

| Opción | Ventajas | Desventajas |
|---|---|---|
| **A. RAM on-chip de doble puerto compartida** (elegida) | Un solo bloque para datos, comandos, estado y eventos. Acceso por punteros en ambos lados. Sin IP extra. | Gasta memoria de la FPGA (M10K). La sincronización la hace el software. |
| B. Buffer en la DDR del HPS, leído por el Nios por el puente FPGA→HPS | Capacidad casi ilimitada. | El Nios pasa a ser maestro del bus del HPS: direcciones, coherencia de caché y latencias más difíciles de depurar. |
| C. IP FIFO de Avalon + mailbox | Control de flujo en hardware, banderas listas. | Profundidad limitada, acceso solo secuencial, más componentes por integrar. |

La C sigue siendo razonable si el equipo prefiere no gastar RAM; el protocolo de comandos
(secciones 5 y 6) no cambiaría.

## 4. Arquitectura y mapa de la RAM compartida

```mermaid
flowchart LR
    subgraph HPS["HPS - Linux (ARM)"]
        SD[(SD)] --> TR[track_reader]
        TR --> PL[player<br/>estado + lista]
        PL --> SK[shm_hps]
    end
    SK -- "comandos + muestras<br/>puente ligero HPS-FPGA" --> SHM
    subgraph FPGA
        SHM[("shared_ram<br/>64 KB doble puerto")]
        SHM -- "puerto s1" --> NIOS["Nios V<br/>shm_nios + main"]
        BTN[Botones PIO] -- IRQ --> NIOS
        NIOS --> DSP[audio_dsp<br/>FIR + bypass]
        NIOS --> FSW[filtros SW]
        DSP --> COD[IP de Audio]
        FSW --> COD
    end
    SHM -. "eventos de botones" .-> SK
```

La RAM compartida tiene dos puertos esclavos Avalon-MM: `s1` para el Nios y `s2` para el HPS,
visto a través del puente ligero HPS→FPGA (a partir de `0xFF200000`, ventana de 2 MB). El
tráfico es bajo: 44,1 kHz estéreo con palabras de 32 bits son **176 400 B/s**.

Todas las direcciones son **desplazamientos en bytes** respecto a `SHM_BASE`. La dirección
absoluta la fija el `.qsys` (`0x0002_0000` para el Nios) y, del lado del HPS, `main_reproductor.c`
(`0xFF20_0000`, `mmap` de `/dev/mem`). Tamaño: **64 KiB**.

| Desplazamiento | Tamaño | Contenido |
|---|---|---|
| `0x0000`–`0x00FF` | 256 B | Bloque de control (4.1) y cola de eventos (`0x80`–`0xBF`) |
| `0x0100`–`0x7FFF` | ~32 KiB | Reservado |
| `0x8000`–`0xFFFF` | 32 KiB | Buffer circular: 8192 palabras de 32 bits |

### 4.1 Bloque de control (palabras de 32 bits)

| Offset | Nombre | Escribe | Descripción |
|---|---|---|---|
| `0x00` | `MAGIC` | HPS | `0x41505232` («APR2»). Se escribe **al final** de la inicialización. |
| `0x04` | `VERSION` | HPS | Versión del protocolo (`1`). |
| `0x08` | `CMD_SEQ` | HPS | Número de secuencia del comando; se escribe **al final**. Nunca vale 0 al usarse. |
| `0x0C` | `CMD_CODE` | HPS | Código del comando (sección 6). |
| `0x10` | `CMD_ARG0` | HPS | `LOAD`: frecuencia de muestreo (8000, 16000 o 44100). |
| `0x14` | `CMD_ARG1` | HPS | `LOAD`: total de tramas de la canción. |
| `0x18` | `CMD_ARG2` | HPS | `LOAD`: número de canción (1…N), para el registro `TRACK`. |
| `0x1C` | `CMD_ACK` | Nios | Se iguala a `CMD_SEQ` cuando termina de ejecutar el comando. |
| `0x20` | `CMD_RESULT` | Nios | 0 OK, 1 frecuencia inválida, 2 estado inválido, 3 comando desconocido. |
| `0x24` | `STATE` | Nios | 0 IDLE, 1 READY, 2 PLAYING, 3 PAUSED, 4 ENDED. |
| `0x28` | `FRAMES_PLAYED` | Nios | Tramas **reales** reproducidas de la canción actual. |
| `0x2C` | `FILTER` | Nios | Filtro activo (0 bypass, 1 pasa-bajos, 2 pasa-banda, 3 eco). |
| `0x30` | `VOLUME` | Nios | Volumen 0–100 (ver pregunta abierta 2). |
| `0x34` | `UNDERRUNS` | Nios | Veces que el buffer estaba vacío en reproducción. |
| `0x38` | `RING_WR` | HPS | Contador de palabras escritas (crece sin máscara). |
| `0x3C` | `RING_RD` | Nios | Contador de palabras leídas (crece sin máscara). |
| `0x40` | `EVT_WR` | Nios | Contador de eventos publicados. |
| `0x44` | `EVT_RD` | HPS | Contador de eventos consumidos. |
| `0x48` | `NIOS_MAGIC` | Nios | `SHM_MAGIC` cuando el Nios ya atiende el protocolo. |
| `0x80`–`0xBF` | `EVT[0..15]` | Nios | 16 palabras de evento: `código \| (argumento << 8)`. |

**Regla de oro: cada campo tiene un solo escritor.** Así no hacen falta cerrojos ni
operaciones atómicas entre procesadores. La fuente de verdad de estos valores es
[`sw/common/shm_protocol.h`](../sw/common/shm_protocol.h).

## 5. Buffer circular

- Cada elemento es una palabra de 32 bits: `[15:0]` = izquierdo, `[31:16]` = derecho, PCM de
  16 bits con signo. **Es el mismo formato que `SAMPLE_IN` de `audio_dsp`** (F-03) y que
  `track_read`, así que no hay que reempaquetar nada.
- Los WAV mono los **duplica `track_read`** (L = R): el buffer siempre contiene tramas estéreo.
- Tamaño `RING_WORDS = 8192` (potencia de 2). `RING_WR` y `RING_RD` son enteros sin signo de 32
  bits que crecen sin máscara; el índice real es `contador & 8191`.
  - Ocupadas: `RING_WR - RING_RD`. Libres: `8192 - (RING_WR - RING_RD)`.
  - La aritmética modular hace correcto el cálculo aunque los contadores den la vuelta.
- **Productor (HPS):** escribe las palabras, ejecuta una barrera de memoria y *después*
  actualiza `RING_WR`.
- **Consumidor (Nios):** lee `RING_WR`, barrera, lee la palabra, barrera y *después* actualiza
  `RING_RD`.
- `SHM_BARRIER()` es `__sync_synchronize()`, que genera `dmb` en ARM y `fence` en RISC-V.

### 5.1 Capacidad

| fs | Duración del buffer lleno (8192 tramas) |
|---|---|
| 44 100 Hz | 186 ms |
| 16 000 Hz | 512 ms |
| 8 000 Hz | 1,02 s |

El HPS debe llamar a `player_tick()` cada ~10 ms; cada llamada rellena hasta llenar el buffer.
El margen contra un retraso de Linux a 44,1 kHz es de ≈ 90–186 ms según el llenado. **Es una
estimación, no una medición**; hay que validarla en la placa. Si no alcanza, se duplica el
buffer a 16 384 palabras (371 ms) con una RAM compartida de 128 KiB.

### 5.2 Vacío (underrun) y fin de canción

- Si el Nios está en `PLAYING` y el buffer está vacío, `shm_nios_pop_frame` devuelve 0 e
  incrementa `UNDERRUNS`; el `main` envía **una trama de silencio** al códec para no perder el
  ritmo. No cuenta para `FRAMES_PLAYED`.
- No hay marca de fin dentro del flujo. `LOAD` informa el total de tramas. Cuando
  `FRAMES_PLAYED == total`, el Nios pasa solo a `ENDED`. El HPS lo detecta y carga la siguiente.
- Si un archivo está cortado y las tramas no alcanzan, el HPS (`player_tick`) lo detecta y salta
  a la siguiente canción en lugar de esperar para siempre.

## 6. Comandos (mailbox)

El HPS escribe los argumentos y el código, luego `CMD_SEQ`, y espera `CMD_ACK == CMD_SEQ`
(límite de 100 ms). Nunca envía un comando nuevo mientras el anterior no esté confirmado.

| Código | Comando | Argumentos | Efecto en el Nios |
|---|---|---|---|
| 1 | `LOAD` | `ARG0`=fs, `ARG1`=tramas, `ARG2`=nº de canción | Vacía el buffer (`RING_RD := RING_WR`), `FRAMES_PLAYED = 0`. Gancho `on_load`: configurar `FS`/`TRACK` de `audio_dsp` y reiniciar filtros. → `READY` |
| 2 | `PLAY` | — | Gancho `on_play` (arrancar el contador). → `PLAYING`; si la canción tiene 0 tramas, → `ENDED` |
| 3 | `PAUSE` | — | Detiene el consumo **sin** vaciar el buffer. Gancho `on_pause`. → `PAUSED` |
| 4 | `STOP` | — | Vacía el buffer, tiempo a cero. Gancho `on_stop`. → `IDLE` |

Transiciones válidas (cualquier otra devuelve `CMD_RESULT = 2`; `LOAD` con una frecuencia que no
sea 8000, 16000 o 44100 devuelve 1 y no cambia nada):

| Desde | `LOAD` | `PLAY` | `PAUSE` | `STOP` |
|---|---|---|---|---|
| IDLE / ENDED | READY | — | — | IDLE |
| READY | READY | PLAYING | — | IDLE |
| PLAYING | READY | — | PAUSED | IDLE |
| PAUSED | READY | PLAYING | — | IDLE |

Siguiente y anterior **no existen** en el protocolo: la lista vive en el HPS, que emite `LOAD`
con la otra canción y luego `PLAY`.

```mermaid
sequenceDiagram
    participant H as HPS
    participant S as RAM compartida
    participant N as Nios V
    H->>H: dejar de escribir en el buffer
    H->>S: ARG0..ARG2, CMD_CODE = LOAD
    H->>S: CMD_SEQ = n   (al final, tras barrera)
    N->>S: detecta CMD_SEQ != CMD_ACK
    N->>N: vaciar buffer, hook on_load
    N->>S: CMD_RESULT = 0, STATE = READY
    N->>S: CMD_ACK = n   (al final, tras barrera)
    H->>S: espera CMD_ACK == n
    H->>S: rellena el buffer, RING_WR avanza
    H->>S: CMD_CODE = PLAY, CMD_SEQ = n+1
    N->>S: STATE = PLAYING, CMD_ACK = n+1
```

### 6.1 Arranque y reinicio

1. El HPS llama a `shm_hps_init`: pone `MAGIC = 0`, espera 2 ms, borra el bloque de control y
   escribe `MAGIC` al final.
2. El Nios (`shm_nios_service`) ve el `MAGIC`, se deja limpio y escribe `NIOS_MAGIC`.
3. El HPS espera con `shm_hps_wait_nios` **antes del primer comando**. El Nios puede arrancar más
   lento que Linux.
4. Si el Nios se reinicia solo (el `NIOS_MAGIC` ya estaba puesto), ignora el último comando
   guardado para no repetirlo.
5. Si un comando vence por tiempo (`-1`), lo más seguro es repetir `shm_hps_init` y volver a
   cargar la canción.

### 6.2 Eventos Nios → HPS (botones)

La ISR de botones llama a `shm_nios_push_event(&n, SHM_EVT_BTN_NEXT, 0)`. Cola de 16 eventos;
si se llena, se descartan los nuevos. El HPS los lee en `player_tick`.

| Código | Evento |
|---|---|
| 1 | `SHM_EVT_BTN_PLAYPAUSE` |
| 2 | `SHM_EVT_BTN_STOP` |
| 3 | `SHM_EVT_BTN_NEXT` |
| 4 | `SHM_EVT_BTN_PREV` |

La latencia de un botón es la de la ISR (microsegundos) más el sondeo del HPS (~10 ms) más un
comando (~1 ms): muy por debajo de los 200 ms del enunciado. **Estimado, no medido.**

## 7. Para quien escriba el `main` del Nios

La librería está en [`sw/niosv/src/shm_nios.h`](../sw/niosv/src/shm_nios.h) y
[`shm_nios.c`](../sw/niosv/src/shm_nios.c). Solo usa punteros `volatile` (sin `alt_*` ni
`IOWR/IORD`), sin libc y sin multiplicaciones. El `main` solo hace lo de abajo; el protocolo ya
está resuelto.

```c
#include "shm_nios.h"

static void on_load(void *ctx, uint32_t fs, uint32_t total, uint32_t track)
{
    /* configurar FS y TRACK de audio_dsp, filters_sw_init(fs), HIST_CLR, TIME_CLR */
}
static void on_play(void *ctx)  { /* CTRL.TIME_EN = 1 */ }
static void on_pause(void *ctx) { /* CTRL.TIME_EN = 0 */ }
static void on_stop(void *ctx)  { /* CTRL.TIME_EN = 0, TIME_CLR */ }

int main(void)
{
    shm_nios_t n;
    shm_nios_hooks_t hooks = { on_load, on_play, on_pause, on_stop, NULL };

    shm_nios_init(&n, (volatile uint32_t *)SHM_RAM_BASE /* de system.h */, &hooks);
    for (;;) {
        shm_nios_service(&n);                 /* atiende los comandos del HPS */
        shm_nios_set_filter(&n, leer_switches());
        shm_nios_set_volume(&n, leer_adc());
        if (codec_tiene_espacio()) {
            uint32_t trama;
            int r = shm_nios_pop_frame(&n, &trama);
            if (r == 1)      escribir_al_codec(aplicar_filtro(trama));
            else if (r == 0) escribir_al_codec(0);   /* vacio: silencio */
        }
    }
}
/* ISR de botones: shm_nios_push_event(&n, SHM_EVT_BTN_NEXT, 0); */
```

Lista de comprobación para ese `main`:

- [ ] Llamar a `shm_nios_service` en **cada vuelta**, más a menudo que cada ~1 ms.
- [ ] No bloquear el lazo esperando al códec: si no hay espacio, seguir dando vueltas.
- [ ] Si algún filtro tarda más que `f_clk / fs` ciclos por trama, el códec se quedará sin datos.
- [ ] La ISR de botones solo publica el evento; no debe llamar a `shm_nios_service`.
- [ ] `SHM_RAM_BASE` sale de `system.h`; el HPS debe ver la misma memoria por el puente.
- [ ] Verificar con `make -C sw/hps nios-check` que `shm_nios.c` sigue compilando para RV32I.

## 8. Lado HPS (Linux)

| Archivo | Qué hace |
|---|---|
| [`sw/hps/shm_hps.c`](../sw/hps/shm_hps.c) | `mmap` de la RAM compartida, comandos con ACK, buffer circular y eventos |
| [`sw/hps/player.c`](../sw/hps/player.c) | Estado, lista, relleno del buffer con `track_read`, avance automático |
| [`sw/hps/shm_sink.c`](../sw/hps/shm_sink.c) | Conecta el reproductor con el protocolo |

Uso básico en el HPS:

```c
volatile uint32_t *mem = shm_hps_map("/dev/mem", 0xFF200000 + OFFSET_SHM, SHM_SIZE_BYTES);
shm_hps_t hps;   shm_hps_init(&hps, mem);   shm_hps_wait_nios(&hps, 2000);
player_sink_t sink;  shm_sink_init(&sink, &hps);
player_t player;     player_init(&player, &pl, &sink);   /* pl viene de playlist_scan */
for (;;) {           /* cada ~10 ms, siempre desde el mismo hilo */
    player_tick(&player);
    usleep(10000);
}
/* desde la UI o la consola: player_play_pause / player_next / player_prev / player_stop */
```

`OFFSET_SHM` depende de la dirección de la RAM compartida en Platform Designer; en el sistema
final es 0 (`shm_ram.s2` al inicio del puente). `shm_hps_map` funciona en la placa. Escrituras siempre de 32 bits (no `memcpy` sobre memoria de
dispositivo). Todas las funciones `player_*` se llaman desde un solo hilo.

## 9. Decisiones tomadas 

| # | Pregunta | Decisión final |
|---|---|---|
| 1 | RAM compartida en el `.qsys` | `shm_ram`: 64 KiB de doble puerto. El Nios la ve en `0x0002_0000` (`s1`) y el ARM en `0xFF20_0000` (`s2`, al inicio del puente ligero). Cabe con el resto: el sistema usa 208 de 397 M10K. Se configuró con `readDuringWriteMode OLD_DATA` para que las palabras de 32 bits sean atómicas entre los dos puertos (con `DONT_CARE` se perdían tramas; ver `metricas.tex`) |
| 2 | Volumen | Lo lee el **Nios** del ADC **LTC2308** (potenciómetro en ADC_IN0), lo suaviza y escribe el registro `GAIN` de `audio_dsp`. Lo publica en `VOLUME` |
| 3 | Frecuencias del códec | El WM8731 con MCLK de 12,288 MHz solo genera 8, 32 y 48 kHz. No remuestrea el HPS: lo hace el **módulo de hardware `remuestreo_0`** (16 → 32 kHz y 44,1 → 48 kHz), con respaldo en software (SW7). Ver `docs/modulo-remuestreo.md` |
| 4 | Reloj del Nios y presupuesto | 50 MHz: 1041 ciclos por trama a 48 kHz. Pasa-banda ~260 y eco ~145 ciclos por trama; el peor caso deja ~40 % de CPU libre |
| 5 | Sondeo o interrupción | Sondeo cada 10 ms en el HPS. Alcanza: el buffer cubre 186 ms a 44,1 kHz |
| 6 | Tamaño del buffer | 32 KiB (8192 tramas). 0 underruns en 83 min |
| 7 | Pantalla | **VGA en modo texto 80×60** manejado por el Nios. Los metadatos los publica el HPS en el bloque `0x0100` de la RAM compartida (protocolo v2, sección 12) |

## 10. Verificación

`make -C sw/hps test` ejecuta el reproductor del HPS y un **Nios simulado** (la misma
`shm_nios.c`) como dos hilos sobre un arreglo que hace de RAM compartida. Un «códec» simulado
guarda todo lo que recibe y se compara contra los archivos, trama por trama.

| Caso | Qué valida |
|---|---|
| Lista completa y vuelta | 3 canciones (8 kHz mono, 16 kHz y 44,1 kHz estéreo), avance automático y regreso a la primera; la tercera supera el buffer, así que ejercita la vuelta y la contrapresión |
| Pausa y reanudar | El consumo se detiene exacto y se reanuda sin perder ni repetir tramas |
| Controles y botones | Siguiente, anterior, stop y eventos de botones inyectados desde el lado Nios |
| Underrun | El HPS se atrasa, el Nios queda sin datos y luego todo se recupera sin pérdidas |
| Comandos inválidos | Estado inválido, frecuencia inválida, comando desconocido, canción de 0 tramas, tiempo límite sin Nios |

**Resultado:** 77 verificaciones, 0 fallos; 30 ejecuciones seguidas (10 de ellas con la CPU
saturada) sin una sola falla.

`make -C sw/hps nios-check` compila `shm_nios.c` para **RV32I** (`-ffreestanding`) y comprueba
que no queden símbolos externos, es decir, sin `__mulsi3` ni `__divsi3`.

**Lo que esta simulación NO valida:** el orden de memoria real entre ARM y RISC-V (en x86 el
orden es más fuerte), el puente HPS-FPGA, los tiempos con un códec de verdad, ni la ISR de
botones. Todo eso se validó después en la placa: 83 min con 0 underruns, avance automático en
20 canciones y latencias de botones dentro de los requisitos (`docs/metricas/metricas.tex`).
La única falla de la integración fue la atomicidad de la RAM compartida, resuelta con
`OLD_DATA` (sección 9).

## 11. Criterios de aceptación de A-07

- [x] Protocolo definido en `sw/common/shm_protocol.h` y documentado.
- [x] Lado Nios (`shm_nios`) y lado HPS (`shm_hps`, `player`) implementados.
- [x] Verificado en simulación en el PC.
- [x] Revisado y aprobado por el equipo (preguntas respondidas en la sección 9).
- [x] RAM compartida agregada al `.qsys` (`shm_ram`) y accesible desde Linux por el puente ligero.
- [x] Probado en la placa.

## 12. Metadatos para la pantalla (protocolo v2)

El Nios maneja la pantalla VGA, pero los metadatos los conoce el HPS (parser WAV de
`sw/storage`). Se agregó un bloque a la RAM compartida (`sw/common/shm_protocol.h`):

| Offset | Campo | Escritor |
|---|---|---|
| 0x0100 | `META_SEQ`: 0 = sin datos; impar = el HPS está escribiendo; par = listo | HPS |
| 0x0104 | número de canción seleccionada (1..N) | HPS |
| 0x0108 | total de canciones | HPS |
| 0x010C | fs del archivo (Hz) | HPS |
| 0x0110 | duración (ms) | HPS |
| 0x0114 | canales del archivo | HPS |
| 0x0118 | estado del reproductor del HPS (`SHM_PST_*`; `EMPTY` = no hay canciones) | HPS |
| 0x0120 | título (64 B, UTF-8 o Latin-1, con NUL) | HPS |
| 0x0160 | artista (64 B) | HPS |
| 0x01A0 | álbum (64 B) | HPS |
| 0x01E0 | nombre del archivo (64 B) | HPS |

**Coherencia sin cerrojos (seqlock de un solo escritor).** El HPS pone `META_SEQ` impar, escribe
los campos y lo deja par (+1). El Nios lee `META_SEQ` (s1), copia, y vuelve a leerlo (s2): si es
impar o `s1 != s2`, la copia pudo mezclar dos canciones y se descarta hasta la próxima vuelta.
Las cadenas se escriben y leen palabra por palabra (32 bits); el HPS las corta sin partir un
carácter UTF-8. El Nios las convierte a ASCII de 7 bits (la fuente del VGA no tiene tildes).

El reproductor (`player.c`) publica con el gancho opcional `sink.meta` cada vez que cambia la
canción seleccionada (aunque esté detenido) o el estado. `shm_hps_init` borra el bloque.

**Frecuencias.** El códec usa MCLK = 12,288 MHz en modo normal (8, 32 y 48 kHz exactos). El
HPS sigue enviando la fs del archivo en `LOAD` (8000, 16000 o 44100; también se aceptan 32000
y 48000) y la FPGA remuestrea por interpolación lineal: 16 kHz → 32 kHz y 44,1 kHz → 48 kHz, con
el módulo `remuestreo_0` (`docs/modulo-remuestreo.md`; SW7 vuelve a la versión en software,
`sw/niosv/src/remuestreo.c`). Los filtros, el FIR y el contador MM:SS trabajan a la fs del
archivo, antes del remuestreo.

**Verificación (29-11).** `make -C sw/hps test`: 100 verificaciones, 0 fallos (antes 77). Las
nuevas: metadatos de la canción 1 al iniciar; la selección cambia con "siguiente" estando
detenido; estados reproduciendo, pausa y detenido; un botón del Nios que cambia de canción;
estrés del seqlock (200 000 publicaciones alternando dos juegos mientras un lector copia sin
pausa: ~110 000 copias aceptadas y 0 mezcladas; sin la segunda lectura de `META_SEQ` la
misma prueba acepta cientos de copias mezcladas y falla); corte de cadenas UTF-8 largas.
