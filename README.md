# Reproductor de Audio Avanzado — Co-diseño HW/SW sobre DE1-SoC

Proyecto 2 de Sistemas Empotrados (CE1113), Instituto Tecnológico de Costa Rica,
Escuela de Ingeniería en Computadores. Reproductor de audio WAV sobre una Altera DE1-SoC
(Cyclone V SoC) con procesamiento en hardware propio.

> **Estado: entregado y probado en la placa.** El sistema arranca desde la microSD sin JTAG,
> reproduce la lista de canciones con sus metadatos en un monitor VGA, aplica tres filtros
> (uno en hardware, dos en software), controla el volumen con un potenciómetro y muestra el
> tiempo en los displays de 7 segmentos. Los requisitos de desempeño se midieron en la placa
> ([Resultados](#resultados)).

## Integrantes

| Nombre | GitHub |
|---|---|
| Fabiola Meléndez Sequeira | [@f4bms](https://github.com/f4bms) |
| Irene Muñoz Castro | [@irefut](https://github.com/irefut) |
| Jeremy Serracin Oporta | [@JeremySO202](https://github.com/JeremySO202) |
| Marco Villatoro Chacón | [@M4V1C](https://github.com/M4V1C) |

## Arquitectura

Cada función está en el elemento que mejor cumple su restricción dominante: el HPS hace lo que
necesita un sistema operativo (SD, FAT, lista), el Nios V hace el tiempo real y la lógica de la
FPGA hace el cálculo por muestra con multiplicaciones.

```mermaid
flowchart LR
    SD[(microSD<br/>FAT + WAV)] --> HPS
    subgraph HPS["HPS - Linux mínimo (Cortex-A9)"]
        ST[storage<br/>WAV + metadatos + lista] --> PL[player]
        PL --> SH[shm_hps]
    end
    SH -- "tramas, comandos y metadatos<br/>(puente ligero HPS-FPGA)" --> SHM
    SHM -- "eventos de botones" --> SH
    subgraph FPGA["FPGA (Cyclone V)"]
        SHM[("shm_ram<br/>64 KiB doble puerto")] --> NIOS["Nios V/m 50 MHz<br/>bare-metal, punteros directos"]
        NIOS --> FSW["filtros SW<br/>pasa-banda / eco"]
        FSW --> DSP["audio_dsp (propio)<br/>FIR HDL, volumen, MM:SS"]
        DSP --> RSM["remuestreo (propio)<br/>16→32 / 44,1→48 kHz"]
        RSM --> COD[IP de Audio<br/>WM8731]
        DSP --> HEX[HEX0-5]
        NIOS --> VGA[VGA texto 80×60]
        KEY[KEY0-3 IRQ] --> NIOS
        SW[SW + potenciómetro ADC] --> NIOS
    end
```

| | HPS (Linux mínimo, Buildroot) | Nios V/m (bare-metal) | Lógica de la FPGA |
|---|---|---|---|
| Rol | SD, FAT, parser WAV, metadatos, lista, siguiente/anterior, avance automático | Lazo de audio en tiempo real, filtros de SW, botones, switches, volumen, pantalla | FIR, ganancia, MM:SS y 7 segmentos, remuestreo, códec, VGA |
| Acceso al hardware | `mmap` de `/dev/mem` sobre el puente ligero | Punteros `volatile` a las bases de `system.h`, sin HAL ni `IOWR/IORD` | — |
| Código | `sw/storage/`, `sw/hps/` | `sw/niosv/app/reproductor/`, `sw/niosv/src/` | `hw/ip/`, `hw/quartus/`, `tools/build_soc.tcl` |

**Camino de cada trama** (par L/R de 16 bits): RAM compartida → filtro de SW (si es pasa-banda o
eco) → `audio_dsp` (FIR en HW o bypass, volumen, contador MM:SS) → `remuestreo` → FIFO del
códec. El WM8731 con MCLK de 12,288 MHz solo genera 8, 32 y 48 kHz; las canciones de 16 y
44,1 kHz se remuestrean a 32 y 48 kHz. Los filtros y el contador trabajan a la fs del archivo.

### Módulos de hardware propios

| Módulo | Qué hace | Documentación |
|---|---|---|
| **`audio_dsp`** | Periférico Avalon-MM: FIR pasa-bajos de 32 taps (fc = 1 kHz, Q1.15, un MAC multiplexado, 67 ciclos por trama), bypass, volumen (`GAIN` Q1.12) y tiempo MM:SS + número de canción en HEX0–5 | [`hw/ip/audio_dsp/README.md`](hw/ip/audio_dsp/README.md) |
| **`remuestreo`** | Interpolación lineal en punto fijo Q24. Núcleo Avalon-ST con adaptador Avalon-MM (opción C1). Se agregó cuando el perfilado mostró que en el Nios no alcanzaba | [`docs/modulo-remuestreo.md`](docs/modulo-remuestreo.md) |

El resto del sistema (Nios V, RAM compartida, IP de Audio, ADC, PIO, VGA, HPS) y su mapa de
memoria están en [`docs/hardware.md`](docs/hardware.md).

## Mapa de memoria (bus de datos del Nios V)

| Bloque | Base | Tamaño | Qué es |
|---|---|---|---|
| `nios_ram` | `0x0000_0000` | 128 KiB | Código, datos y pila del Nios |
| `shm_ram` | `0x0002_0000` | 64 KiB | RAM compartida con el HPS (el ARM la ve en `0xFF20_0000`) |
| `jtag_uart` | `0x0003_0000` | 8 B | Consola de depuración |
| `cpu.timer_sw_agent` | `0x0003_0040` | 64 B | `mtime` / `mtimecmp` (50 MHz) |
| `pio_key` / `pio_sw` / `pio_ledr` | `0x0003_0080` / `0x0003_0090` / `0x0003_00A0` | 16 B c/u | Botones (IRQ 1), switches y LEDs |
| `audio_0` / `av_config_0` | `0x0003_0100` / `0x0003_0110` | 16 B c/u | IP de Audio (FIFO) y configuración I²C del WM8731 |
| `adc_0` | `0x0003_0120` | 32 B | ADC LTC2308 (potenciómetro en ADC_IN0) |
| **`remuestreo_0`** | `0x0003_0140` | 32 B | Módulo propio 2 |
| **`audio_dsp_0`** | `0x0003_0200` | 256 B | Módulo propio 1 |
| `vga_char_0` | `0x0003_0300` (control), `0x0005_0000` (texto) | 8 B / 8 KiB | VGA en modo texto 80×60 |

Detalle e IRQ en [`docs/hardware.md`](docs/hardware.md); protocolo de la RAM compartida en
[`docs/interfaz-hps-nios.md`](docs/interfaz-hps-nios.md).

![Sistema en Platform Designer](docs/img/pd_sistema_completo.png)

## Interfaz del módulo `audio_dsp`

Esclavo Avalon-MM de 32 bits con direccionamiento por palabra (256 bytes) y `waitrequest`.
Offsets en bytes desde `0x0003_0200`:

| Offset | Registro | Acceso | Contenido |
|---|---|---|---|
| `0x00` | `ID` | RO | `0x41554431` ("AUD1") |
| `0x04` | `CTRL` | RW | `[0]` FIR_EN · `[1]` HIST_CLR (pulso) · `[2]` TIME_EN · `[3]` TIME_CLR (pulso) · `[4]` HEX_EN |
| `0x08` | `STATUS` | RO / W1C | `[0]` BUSY · `[1]` SAT (escribir 1 la borra) |
| `0x0C` | `SAMPLE_IN` | WO | `[15:0]` L · `[31:16]` R. Escribir procesa un par |
| `0x10` | `SAMPLE_OUT` | RO | `[15:0]` L · `[31:16]` R. Detiene el bus (`waitrequest`) mientras el FIR calcula |
| `0x14` | `GAIN` | RW | `[12:0]` Q1.12 (4096 = ×1) |
| `0x18` | `FS` | RW | `[16:0]` pares por segundo |
| `0x1C` | `TIME` | RO | `[5:0]` segundos · `[14:8]` minutos |
| `0x20` | `TRACK` | RW | `[6:0]` número de canción |
| `0x24` | `FRAME_CNT` | RO | Pares escritos desde el último TIME_CLR |
| `0x80`–`0xFC` | `COEF[0..31]` | RW | Coeficientes del FIR, Q1.15 |

Transacción con el FIR en simulación: escritura de `SAMPLE_IN`, lectura de `SAMPLE_OUT` con
`waitrequest` durante 66 ciclos y el dato listo (entre los cursores, 1330 ns):

![Transacción con el FIR](docs/img/onda_audio_dsp_fir.png)

Puertos, integración en Platform Designer y uso desde el Nios:
[`hw/ip/audio_dsp/README.md`](hw/ip/audio_dsp/README.md). El módulo `remuestreo` está en
[`docs/modulo-remuestreo.md`](docs/modulo-remuestreo.md).

## Evidencia de funcionamiento de los filtros

Respuesta en frecuencia de los cuatro modos que se eligen con SW1–SW0, calculada con los
modelos de punto fijo que verifican el hardware y el software bit a bit (`tools/gen_coefs.py`):

![Comparación de los 4 modos](docs/img/resp_comparacion.png)

Los tres filtros aplicados a música real (*Suite Doble – Profanar*, 44,1 kHz): el FIR corta
sobre 1 kHz, el pasa-banda quita graves y agudos, y el eco conserva el espectro
([detalle](docs/verifica/filtros_audio_real.md)):

![Espectro con música real](docs/img/fft_suite_doble_profanar_44100.png)

En la placa, el cambio de filtro llega al audio en máx. 26 ms (requisito < 100 ms).

## Controles

| Control | Función |
|---|---|
| KEY3 / KEY2 / KEY1 / KEY0 | Anterior / play-pausa / stop / siguiente (interrupción en el Nios; el HPS decide) |
| SW1–SW0 | Filtro: `00` sin filtro, `01` pasa-bajos FIR (hardware), `10` pasa-banda (software), `11` eco (software) |
| SW7 | Arriba: remuestreo en software (para comparar con el módulo de hardware) |
| SW9–SW8 | Nivel del códec: −30, −20, −10, 0 dB |
| Potenciómetro (J15, ADC_IN0) | Volumen, de silencio a 0 dB (registro `GAIN` de `audio_dsp`) |
| HEX3–HEX0 / HEX5–HEX4 | Tiempo MM:SS / número de canción |
| Monitor VGA | Título, artista, álbum, canción n/N, tiempo, duración, barra de avance, filtro y volumen |
| LEDR3–0 / 5 / 6 / 7 | Filtro activo / fuente HPS / pausa / reproduciendo; LEDR9 latido, LEDR8 reset liberado |

El reset es de encendido (POR) en hardware; ningún botón ni switch reinicia el sistema.

## Estructura del repositorio

```
.
├── hw/
│   ├── ip/audio_dsp/        Módulo propio 1: FIR, ganancia, MM:SS y 7 seg (+ _hw.tcl)
│   ├── ip/remuestreo/       Módulo propio 2: remuestreador (núcleo Avalon-ST + adaptador MM)
│   └── quartus/             Proyecto Quartus: top-level, pines (.qsf), tiempos (.sdc), .qsys
├── sim/                     Testbenches (Questa e Icarus), scripts run_*.sh y vectores
├── sw/
│   ├── common/              shm_protocol.h: contrato HPS ↔ Nios V
│   ├── storage/             Parser WAV, metadatos, lista y lectura de muestras (HPS)
│   ├── hps/                 Reproductor del HPS y protocolo; simulación HPS + Nios en el PC
│   └── niosv/
│       ├── app/reproductor/ Programa final del Nios V
│       ├── src/             Filtros de SW, protocolo, pantalla, remuestreo, códec, ADC, PIO
│       ├── hw_tests/        Pruebas aisladas en la placa (hola, botones, tono, VGA, 7 seg…)
│       └── test/            Pruebas en el PC (filtros de SW, pantalla)
├── tools/                   build_soc.tcl (genera el .qsys), Buildroot, modelos de los filtros,
│                            preparación de la música y de la imagen de la SD
├── scripts/                 build-hw, build-sw, program, terminal y serial (PowerShell y bash)
└── docs/                    Diseño, puesta en marcha, verificación, métricas e imágenes
```

## Cómo construirlo y ejecutarlo

La guía completa, con los comandos y una tabla de síntomas, está en
[`docs/puesta-en-marcha.md`](docs/puesta-en-marcha.md). En resumen:

1. **Hardware** (PowerShell): `scripts\build-hw.ps1` genera el `.qsys` desde
   `tools/build_soc.tcl`; luego se compila `hw\quartus\de1_soc.qpf`.
2. **Software del Nios**: `scripts\build-sw.ps1 sw\niosv\app\reproductor` y actualizar la RAM
   del `.sof` (`quartus_cdb --update_mif` + `quartus_asm`).
3. **Linux en la microSD** (WSL): `tools/buildroot/build_de1soc.sh` arma la imagen con U-Boot,
   el kernel, el `.rbf` de la FPGA y el reproductor con arranque automático. Se graba con Rufus
   o balenaEtcher.
4. **Música**: WAV PCM de 16 bits a 8, 16 o 44,1 kHz en la carpeta `musica` de la SD;
   `tools/preparar_musica.sh` convierte y escribe los metadatos según `docs/canciones.csv`.
5. **Placa**: SW10 (MSEL) en `01010` (FPP). Al encender, U-Boot configura la FPGA y Linux
   arranca el reproductor solo.

Requisitos: Quartus Prime Lite 25.1std con Nios V y Questa; Python 3 con `requirements.txt`;
en Linux/WSL, `build-essential`, `gcc-arm-linux-gnueabihf`, `iverilog`, `dosfstools`, `mtools`
y lo que pide Buildroot (`bc wget cpio rsync unzip file`).

## Verificación

| Qué | Cómo | Resultado | Evidencia |
|---|---|---|---|
| `fir_pbajo` | Testbench bit a bit contra el modelo de Python, 3 fs | 10 032 pares, 0 errores | `docs/verifica/tb_fir_pbajo.txt` |
| `ganancia` | Bordes, ×1 exacto y pares aleatorios | 20 776 pruebas, 0 errores | `docs/verifica/tb_ganancia.txt` |
| `time_7seg` | Casos dirigidos y ciclos aleatorios contra un modelo | 529 882 ciclos, 0 errores | `docs/verifica/tb_time_7seg.txt` |
| `audio_dsp` completo | Por el bus Avalon, como el Nios (TC1–TC10) | 19 casos PASS, 0 pendientes | `docs/verifica/prueba_audio_dsp.md` |
| `remuestreo` | Núcleo y periférico contra el mismo `remuestreo.c` del Nios, con pruebas de mutación | 16/16 OK, 0 diferencias | `docs/modulo-remuestreo.md` |
| Filtros de SW | Bit a bit contra el modelo, en el PC; sin `__mulsi3`/`__divsi3` en RV32I | 57 318 pares, 0 errores | `docs/verifica/test_filters_sw.txt` |
| Filtros con música real | Modelo bit a bit sobre un WAV; espectros antes/después | — | `docs/verifica/filtros_audio_real.md` |
| Protocolo HPS ↔ Nios | HPS y Nios reales como dos hilos en el PC | 100 verificaciones, 0 fallos | `docs/interfaz-hps-nios.md` |
| Almacenamiento | Pruebas unitarias, ARM en `qemu-arm` y Linux en QEMU | 58 verificaciones, 0 fallos | `docs/storage.md` |
| Sistema completo | Sesión continua en la placa | 83 min, 0 underruns | `docs/evidencia/` |

**Videos de la demostración en la placa:** [carpeta de Google Drive](https://drive.google.com/drive/folders/12hfHmKoXdnSIgd4j2HfqJ2po0seJ7CTt?usp=sharing)

## Resultados

Requisitos medidos en la placa (detalle y método en
[`docs/metricas/metricas.tex`](docs/metricas/metricas.tex)):

| Requisito | Medido | Límite |
|---|---|---|
| Arranque: encendido → música | 5,77 s | < 10 s |
| Botón → pantalla actualizada | máx. 115 ms | < 200 ms |
| Siguiente/anterior → audio nuevo | máx. 33,5 ms | < 2 s |
| Cambio de filtro → audio filtrado | máx. 26 ms | < 100 ms |
| Estabilidad | 83 min sin underruns ni reinicios | — |

| Recurso (sistema final) | Uso |
|---|---|
| ALMs | 4613 (14 %); módulos propios: `audio_dsp` 870,8 y `remuestreo` 91,4 |
| Memoria en bloque | 208 M10K (52 %), sobre todo la RAM del Nios (128 KiB) y la compartida (64 KiB) |
| DSP | 5 (3 de `audio_dsp`, 2 de `remuestreo`) |
| Tiempos | `CLOCK_50`: Fmax 79,9 MHz (requerido 50 MHz); todos los slacks positivos |
| Potencia (estimación sin vectores) | FPGA 725,9 mW; FPGA + HPS 2118,8 mW; `audio_dsp` 7,3 mW, `remuestreo` 2,2 mW |

Costo de los filtros en el Nios: pasa-banda ~260 ciclos y eco ~145 ciclos por trama, de un
presupuesto de 1041 ciclos a 48 kHz. El peor caso medido (pasa-banda a 44,1 kHz) deja ~40 % de
CPU libre. La discusión de la partición HW/SW está en la última sección de `metricas.tex`.

## Formato de las canciones

- WAV PCM de 16 bits, mono o estéreo, a 8000, 16000 o 44100 Hz. Los mono se duplican a L = R.
- Metadatos en el chunk `LIST/INFO` del mismo WAV: `INAM` (título), `IART` (artista) e
  `IPRD` (álbum), hasta 63 caracteres. La duración se calcula del tamaño de los datos.
- Sin etiquetas, se usa el nombre del archivo `Artista - Titulo.wav`; si no tiene ` - `, el
  nombre es el título y el artista queda como `Desconocido`.
- Para escribir etiquetas: `ffmpeg -i in.wav -metadata title="..." -metadata artist="..."
  -metadata album="..." out.wav` (o `tools/preparar_musica.sh`).

## Limitaciones conocidas

- La lista admite hasta 32 canciones (`PLAYLIST_MAX` en `sw/storage/playlist.h`).
- La fuente del VGA solo tiene ASCII de 7 bits: las tildes se muestran como la letra sin tilde.
- El eco puede saturar con canciones masterizadas muy fuerte (hasta ~4,5 % de muestras); la
  corrección propuesta está en `docs/verifica/filtros_audio_real.md`.
- El Nios sondea la FIFO del códec sin dormir: liberar CPU no ahorra energía. Para ahorrar
  habría que usar `wfi` hasta la interrupción de la FIFO.
- El remuestreo usa la opción C1 (el Nios sigue moviendo cada trama). La opción C2, con el
  mismo núcleo entre FIFOs y sin el Nios, queda como trabajo futuro.
- La potencia es una estimación sin vectores de simulación (confianza baja según Quartus).

## Documentación

| Documento | Contenido |
|---|---|
| [`docs/puesta-en-marcha.md`](docs/puesta-en-marcha.md) | Construir, grabar la SD, arrancar y resolver problemas |
| [`docs/hardware.md`](docs/hardware.md) | Sistema de Platform Designer, mapa de memoria, IRQ, VGA, ADC |
| [`hw/ip/audio_dsp/README.md`](hw/ip/audio_dsp/README.md) | Módulo `audio_dsp`: interfaces, registros, integración y `time_7seg` |
| [`docs/modulo-remuestreo.md`](docs/modulo-remuestreo.md) | Módulo `remuestreo`: algoritmo, arquitectura, verificación y resultados |
| [`docs/interfaz-hps-nios.md`](docs/interfaz-hps-nios.md) | Protocolo HPS ↔ Nios V sobre la RAM compartida |
| [`docs/storage.md`](docs/storage.md) | Almacenamiento: parser WAV, lista y decisión de Linux en el HPS |
| [`docs/verifica/`](docs/verifica/) | Resultados de los testbenches y pruebas |
| [`docs/metricas/metricas.tex`](docs/metricas/metricas.tex) | Recursos, tiempos, potencia, mediciones en la placa y partición HW/SW |

## Flujo de trabajo Git

- Ramas: `main` (estable), `develop` (integración), `feat/<tema>` (una por funcionalidad).
- Commits en [Conventional Commits](https://www.conventionalcommits.org/es/): `feat:`,
  `fix:`, `docs:`, `test:`, `build:`, `chore:`.
- Los cambios entran a `develop` por *pull request*; los issues describen cada tarea.

## Licencia

Ver [LICENSE](LICENSE).
