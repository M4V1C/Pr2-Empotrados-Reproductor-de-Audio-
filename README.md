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

### Arquitectura de hardware

El HPS entrega muestras y metadatos por la RAM compartida, mientras el Nios mueve cada trama por
los bloques de tiempo real.

```mermaid
flowchart LR
    HPS[HPS] <-->|muestras, metadatos y eventos| SHM[(shm_ram 64 KiB)]
    SHM <--> N[ Nios V/m · 50 MHz ]
    KEY[KEY, SW, ADC] --> N
    N --> FS[filtros de software<br/>pasa-banda / eco]
    FS --> DSP[audio_dsp<br/>FIR / ganancia]
    DSP --> RS[remuestreo<br/>interpolación lineal]
    RS --> CODEC[WM8731<br/>salida de audio]
    DSP --> HEX[HEX0–HEX5<br/>tiempo y pista]
    N --> VGA[VGA texto<br/>80 × 60]
```

### Arquitectura de software

Linux en el HPS administra archivos y pistas; el Nios V/m ejecuta el lazo de audio bare-metal y
actualiza la interfaz. Se comunican mediante una RAM de doble puerto de 64 KiB, mapeada en
`0x0002_0000` para el Nios y `0xFF20_0000` para el HPS. El HPS produce tramas estéreo de 32 bits
en un buffer circular de 8192 palabras (hasta 1,02 s a 8 kHz); el Nios consume las tramas al
ritmo del códec. Un mailbox permite al HPS enviar `LOAD`, `PLAY`, `PAUSE` y `STOP`, con secuencia
y confirmación (`CMD_SEQ`/`CMD_ACK`); los botones viajan de regreso en una cola de eventos. Cada
campo tiene un único escritor y se usan barreras de memoria, sin mutex entre Linux y bare-metal.
Los metadatos de canción se publican mediante un contador de secuencia tipo seqlock para que el
Nios no lea títulos mezclados durante una actualización. El detalle de offsets, estados,
transiciones y coherencia se puede encontrar con mayor detalle en la [especificación del protocolo HPS–Nios](docs/interfaz-hps-nios.md).

```mermaid
flowchart LR
    subgraph HPS[HPS · Linux mínimo]
        SD[microSD / FAT] --> WAV[Montaje y parser WAV]
        WAV --> LISTA[Lista y metadatos]
        LISTA --> PLAYER[Player HPS]
        PLAYER --> BRIDGE[shm_hps · puente ligero]
    end
    subgraph FPGA[FPGA · Nios V/m bare-metal]
        RAM[(shm_ram)] --> PROTO[Protocolo compartido]
        PROTO --> LOOP[Lazo de audio]
        LOOP --> FILTER[Filtros SW opcionales]
        FILTER --> HW[audio_dsp y remuestreo]
        INPUT[Botones, switches y ADC] --> CTRL[Controles / estado]
        CTRL --> LOOP
        CTRL --> UI[UI VGA y LEDs]
    end
    BRIDGE <-->|muestras, comandos, metadatos y eventos| RAM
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

| Módulo | Qué hace | Guía técnica ampliada |
|---|---|---|
| **`audio_dsp`** | Periférico Avalon-MM para FIR de 32 taps a 1 kHz, bypass, ganancia Q1.12 y contador MM:SS/HEX. El FIR comparte un MAC entre L/R y tarda 67 ciclos por trama; el acceso Avalon se suspende con `waitrequest` mientras calcula. | La [guía de `audio_dsp`](hw/ip/audio_dsp/README.md) explica sus puertos, bloques RTL y registros. También incluye un ejemplo de acceso desde el Nios y los pasos para agregar y exportar la IP en Platform Designer. |
| **`remuestreo`** | Interpolador lineal Q24: el núcleo usa Avalon-ST `valid/ready`; el adaptador C1 lo expone como registros Avalon-MM para que el Nios escriba entradas y lea salidas. Se añadió porque la interpolación por software no daba margen a 44,1 kHz. | La [guía del remuestreador](docs/modulo-remuestreo.md) explica el algoritmo Q24, el protocolo `valid/ready`, los registros y las pruebas bit a bit. |

El SoC integra el Nios V/m y su RAM local, la RAM compartida, PIO de botones/switches/LEDs,
temporizador, ADC, audio, VGA y el HPS con su puente ligero. Las bases se fijan en el diseño de
Platform Designer para que las aplicaciones del Nios usen direcciones estables.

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

Las interrupciones del Nios vienen de `jtag_uart` (IRQ 0) y `pio_key` (IRQ 1). La pantalla usa un Character
Buffer de 80×60 caracteres ASCII, con dirección de celda `fila × 128 + columna`; una FIFO separa
el reloj del Nios a 50 MHz del reloj de píxel VGA a 25 MHz. El ADC LTC2308 lee el potenciómetro
por ADC_IN0. En el [resumen de hardware y asignaciones](docs/hardware.md) se amplía un poco la conexión de VGA,
pinout, IRQ y los rangos de inicio/fin de cada esclavo Avalon.

![Sistema en Platform Designer](docs/img/pd_sistema_completo.png)

![Mapa de direcciones de Platform Designer](docs/img/pd_mapa_memoria.png)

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

En `audio_dsp`, el puerto `clk` usa el reloj del Nios (50 MHz), `rst` se activa con nivel alto y el
esclavo Avalon-MM de 32 bits se conecta a `cpu.data_manager` en la base `0x0003_0200`. El conduit
`hex` exporta seis salidas de 7 segmentos activas en bajo hacia HEX0–HEX5. El Nios escribe cada
par L/R en `SAMPLE_IN`; lee `SAMPLE_OUT` y el bus espera automáticamente si el FIR está ocupado.
Los registros anteriores permiten habilitar FIR/tiempo, ajustar ganancia/fs/pista y cargar taps.
En la siguiente guía de [integración de `audio_dsp`](hw/ip/audio_dsp/README.md) se puede encontrar una explicación más detallada sobre la configuración del Component Editor, el conexionado y la asignación del conduit/pines.

![Interfaces de audio_dsp en Component Editor](docs/img/pd_component_signals.png)

El segundo periférico, `remuestreo_mm`, se accede con palabras de 32 bits. `PASO` configura
`fs_entrada/fs_salida` en Q24; el driver escribe tramas estéreo en `ENTRADA` y lee la muestra
interpolada de `SALIDA`. `ESTADO` informa si el núcleo necesita una entrada, tiene una salida
lista o detectó un uso fuera de protocolo; `CTRL.CLEAR` reinicia fase e historial.

| Offset | Registro | Uso |
|---|---|---|
| `0x00` | `ID` (RO) | Identificación `RSM1` (`0x52534D31`) |
| `0x04` | `CTRL` (WO) | Bit 0 `CLEAR`: limpia fase, muestras previas y error |
| `0x08` | `PASO` (RW) | Razón de muestreo en Q24 |
| `0x0C` | `ENTRADA` (WO) | Trama L/R de 16 bits empaquetada en 32 bits |
| `0x10` | `SALIDA` (RO) | Trama interpolada L/R |
| `0x14` | `ESTADO` (RO) | Bit 0 necesita entrada, bit 1 salida lista, bit 2 error pegajoso |

En la [documentación detallada del remuestreador](docs/modulo-remuestreo.md) se incluyen ecuaciones,
límites de la interpolación, diagramas de handshake, pruebas de mutación y costo medido en placa.

![Interfaces del módulo remuestreo](docs/img/pd_remuestreo_signals.png)

## Evidencia de funcionamiento de los filtros

Respuesta en frecuencia de los cuatro modos que se eligen con SW1–SW0, calculada con los
modelos de punto fijo que verifican el hardware y el software bit a bit (`tools/gen_coefs.py`):

![Comparación de los 4 modos](docs/img/resp_comparacion.png)

La comprobación con música real procesa un fragmento estéreo de 20 s a 44,1 kHz (882 000
tramas) con los mismos modelos enteros que se comparan bit a bit contra el HDL y el C del Nios.
El FIR conserva la banda hasta cerca de 1 kHz y llega a unos −60 dB sobre 3,5 kHz; el pasa-banda
atenúa más de 40 dB bajo 30 Hz y cerca de 25 dB a 10 kHz, dejando la zona de voz/música entre
aprox. 300 Hz y 1 kHz. El eco repite a 100 ms y conserva el espectro, pero puede saturar si la
canción está muy comprimida: el fragmento analizado saturó 0,20 % de las muestras y otro tema
de alto nivel llegó a 4,5 %. El corte espectral alrededor de 16 kHz ya estaba en el WAV fuente,
no lo provocan los filtros. También en el [informe de audio real](docs/verifica/filtros_audio_real.md)
se describe  un poco más sobre el fragmento, comando de prueba, mediciones de pico/saturación y limitaciones.

![Espectro con música real](docs/img/fft_suite_doble_profanar_44100.png)

Las figuras de arriba son modelos de frecuencia; adicionalmente se simularon transacciones del
bus Avalon, máquina de estados FIR, ganancia, temporizador, handshake y remuestreador. La tabla
de [Verificación](#verificación) resume qué compara cada banco, tamaño de prueba y resultado;
los archivos [`docs/verifica/`](docs/verifica/) son los logs y procedimientos para reproducir
esas comprobaciones.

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

El flujo de instalación, compilación y puesta en marcha completo está resumido en esta sección. Sin embargo, en el siguiente archivo de documentación se puede encontrar información adicional de diagnóstico y puesta en marcha:
[`docs/puesta-en-marcha.md`](docs/puesta-en-marcha.md).
Resumen del flujo:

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

### Instalación y configuración del entorno

1. Clonar el repositorio y abrir una terminal en su raíz. Para compilar el hardware se requiere
  **Quartus Prime Lite 25.1std** para Cyclone V con **Platform Designer**, herramientas **Nios V**
  y **RiscFree**. **Questa** se necesita para las simulaciones que usan ModelSim/Questa. Instalar
  los componentes desde el instalador de Intel/Altera y configurar la licencia que corresponda
  a la edición instalada.
2. Instalar Python 3 y las dependencias de análisis y generación de gráficas:
  ```bash
  python3 -m venv .venv
  source .venv/bin/activate
  python -m pip install -r requirements.txt
  ```
  En Windows, ejecutar `py -m venv .venv`, activar con
  `.\.venv\Scripts\Activate.ps1` e instalar con `python -m pip install -r requirements.txt`.
3. En Linux o WSL, cargar las rutas de Quartus, Platform Designer, Nios V y Questa antes de usar
  las herramientas manualmente:
  ```bash
  source scripts/env.sh
  ```
  El script presupone `~/altera_lite/25.1std`. Si Quartus está instalado en otra ruta, definir
  `ALTERA_ROOT` antes de cargarlo. Para Questa Starter también configura
  `SALT_LICENSE_SERVER` (por defecto `~/.altera.quartus/questa_lic.dat`). En Windows, los
  scripts PowerShell cargan `scripts/env.ps1`; su ruta predeterminada es
  `C:\altera_lite\25.1std` y puede cambiarse con `$env:ALTERA_ROOT`.
4. Para generar la imagen Linux/SD en Ubuntu/WSL se requiere además el conjunto host que verifica
  `tools/buildroot/build_de1soc.sh`: `make`, `gcc`, `g++`, `wget`, `cpio`, `unzip`, `rsync`,
  `bc`, `file`, `patch`, `perl` y `python3`. Para preparar música se requiere `ffmpeg` y
  `ffprobe`; las herramientas de simulación también pueden requerir `iverilog`.

Los scripts de build cargan el entorno de Quartus automáticamente. Consulte
[`scripts/env.sh`](scripts/env.sh) y [`scripts/env.ps1`](scripts/env.ps1) para los detalles de
rutas y variables. El procedimiento completo de placa, SD y consola está más abajo en este README;
[`docs/puesta-en-marcha.md`](docs/puesta-en-marcha.md) conserva notas complementarias.

### Generación con Platform Designer y compilación Quartus

La fuente de verdad del SoC es `tools/build_soc.tcl`; `hw/quartus/soc_system.qsys` y su HDL son
generados. No editar el `.qsys` generado a mano: realizar cambios en el TCL y regenerar. Desde
la raíz del repositorio:

```bash
# Linux / WSL (Quartus instalado en Linux)
scripts/build-hw.sh

# Windows PowerShell
powershell -ExecutionPolicy Bypass -File scripts\build-hw.ps1
```

Los scripts ejecutan `qsys-script` para crear el sistema y `qsys-generate` para generar HDL de
síntesis y `.sopcinfo`, usando `hw/ip/` como ruta de búsqueda de IP. Para revisar el diseño
gráficamente, abrir `hw/quartus/soc_system.qsys` en Platform Designer; los módulos del grupo
aparecen como `audio_dsp` y `remuestreo_mm`. Al regenerar, verificar las conexiones de reloj,
reset y Avalon-MM, las bases de los periféricos y las exportaciones de VGA/HEX. Las capturas
están en `docs/img/pd_sistema_completo.png` y `docs/img/pd_mapa_memoria.png`.

Generar el programa del Nios después de Platform Designer:

```bash
# Linux / WSL
scripts/build-sw.sh sw/niosv/app/reproductor

# Windows PowerShell
powershell -ExecutionPolicy Bypass -File scripts\build-sw.ps1 sw\niosv\app\reproductor
```

Después de generar Platform Designer, compilar el proyecto Quartus (`hw/quartus/de1_soc.qpf`):

```bash
cd hw/quartus
quartus_sh --flow compile de1_soc
```

Para actualizar únicamente el programa del Nios, volver a generar su `.hex` y ejecutar
`quartus_cdb --update_mif de1_soc` seguido de `quartus_asm de1_soc` desde `hw/quartus`. El flujo
de JTAG, creación del `.rbf` comprimido y grabación de la microSD se describe a continuación.

### Crear la microSD y arrancar la placa

1. **Crear el bitstream para el arranque autónomo.** Después de compilar el SoC, desde
  `hw/quartus` generar el `.rbf` comprimido que carga U-Boot:
  ```bash
  quartus_cpf -c -o bitstream_compression=on \
    output_files/de1_soc.sof output_files/soc_system.rbf
  ```
   En PowerShell, desde `hw\quartus`:
   ```powershell
   quartus_cpf -c -o bitstream_compression=on `
     output_files\de1_soc.sof output_files\soc_system.rbf
   ```
   El script de Buildroot necesita encontrar `hw/quartus/output_files/soc_system.rbf`.
2. **Armar la imagen Linux.** En Ubuntu/WSL, desde la raíz del repositorio:
  ```bash
  tools/buildroot/build_de1soc.sh
  ```
  Buildroot compila U-Boot, Linux y el reproductor HPS y deja `build/sdcard_de1soc.img`.
  Conviene que el árbol de compilación de Buildroot quede en el disco Linux (por defecto
  `~/pr2-br`), no dentro de `/mnt/c`, para evitar problemas y lentitud de I/O.
3. **Grabar y cargar música.** Grabar `build/sdcard_de1soc.img` con Rufus en modo imagen DD o
  balenaEtcher. Al volver a conectar la tarjeta a Windows, abrir la partición `BOOT` y copiar
  WAV a `musica/`. Para convertir fuentes y escribir metadatos:
  ```bash
  tools/preparar_musica.sh build/fuentes build/musica
  ```
  El catálogo de ejemplo está en [`docs/canciones.csv`](docs/canciones.csv). Se aceptan WAV PCM
  de 16 bits, mono o estéreo, a 8, 16 o 44,1 kHz; mono se duplica a L/R.
4. **Configurar modo de arranque.** Con la placa apagada, poner SW10 (el banco de DIP debajo de
  la placa) en modo FPP `01010`: SW10.1 ON, SW10.2 OFF, SW10.3 ON, SW10.4 OFF y SW10.5 ON
  (ON representa 0 en MSEL). Este ajuste es necesario para que el HPS pueda configurar la FPGA
  desde el `.rbf` de la SD.
5. **Arrancar y verificar.** Insertar la microSD, conectar UART y abrir la consola a 115200 baud,
  8N1. En Windows:
  ```powershell
  powershell -ExecutionPolicy Bypass -File scripts\serial.ps1 -Puerto COMx
  ```
  Encender la placa: U-Boot carga `soc_system.rbf`, configura la FPGA, habilita el puente y
  arranca Linux; el servicio inicia el reproductor automáticamente. La consola debe anunciar
  el número de canciones y `Nios listo (protocolo v2)`; el VGA muestra la pista y sus metadatos.
  KEY2 inicia/pausa, KEY0 y KEY3 cambian de pista; el resto de controles está en
  [Controles](#controles). La primera reproducción debe ocurrir en menos de 10 s desde el
  encendido.

Para depurar por JTAG en vez de arrancar desde la SD, programar con
`powershell -ExecutionPolicy Bypass -File scripts\program.ps1` y abrir
`powershell -ExecutionPolicy Bypass -File scripts\terminal.ps1`. Sin Linux/HPS, el VGA muestra
“Esperando al HPS”; eso es esperado. Si la SD no contiene un `.rbf`, el reproductor espera a que
se programe el `.sof` por JTAG.

### Diagnóstico rápido en la placa

| Síntoma | Qué revisar |
|---|---|
| No aparece U-Boot por UART | Regrabar la imagen completa; probar microSD de 2–32 GB y verificar UART a 115200 8N1. |
| Se congela tras anunciar las canciones | Revisar SW10 en FPP `01010`. En U-Boot, `md.l 0xff706000 1` permite comprobar MSEL: FPP debe mostrar `0x5_` y un modo distinto de 4; `0x94` indica AS, que causa este problema. |
| El puente HPS–FPGA no aparece | Confirmar que U-Boot ejecutó `bridge enable`; si queda en el prompt, ejecutar `bridge enable` y luego `run distro_bootcmd`. |
| El Nios no responde | Confirmar que el `.sof` incluye `nios_ram.hex` y revisar la consola JTAG; el registro de diagnóstico en `0xFF200048` debe devolver el MAGIC `0x41505232`. |
| VGA muestra “Esperando al HPS” con Linux iniciado | Verificar que el reproductor HPS esté corriendo y escriba el MAGIC `0x41505232` en la RAM compartida, visible desde `0xFF200000`. |
| Monitor sin señal | Confirmar PLL de video, reloj de píxel de 25 MHz y asignación VGA del `.qsf`; la prueba aislada `sw/niosv/hw_tests/vga` debe leer la resolución `0x003c0050`. |
| Monitor sincroniza pero queda negro | Verificar que el Nios escriba el Character Buffer y las bases VGA (`0x00050000` para texto y `0x00030300` para control). |
| Audio con ruido o cortes | Revisar `CPU audio` y `underruns` en VGA/terminal; comprobar que `audio_pll_0` genera MCLK de 12,288 MHz y que `fs codec` sea 8, 32 o 48 kHz. |
| Falta título o artista | El WAV no trae `LIST/INFO`: se usa `Artista - Titulo.wav`; sin separador, el nombre se toma como título. |

Para intervenir la FPGA mientras Linux está ejecutándose, detener primero el servicio del
reproductor (`/etc/init.d/S90reproductor stop`), programar por JTAG y volver a iniciarlo. En la
consola serie, F12 sale del monitor; evitar seleccionar texto porque puede pausar la terminal.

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
| Sistema completo | Sesión continua en la placa | 83 min, 0 underruns | [Consola HPS](docs/evidencia/consola_hps_estabilidad_20261130.log), [mediciones Nios](docs/evidencia/nios_med_estabilidad_20261130.log) |

**Videos de la demostración en la placa:** [Video 1: Demostración de funcionamiento](https://youtube.com/shorts/A0EzTbKBGQU?si=5CGFqsOzlX-XB0Dn), [Video 2: Pausa de reproducción y 7 segmentos](https://youtube.com/shorts/A0EzTbKBGQU?si=5CGFqsOzlX-XB0Dn), [Video 3: Volumen y Filtros](https://youtube.com/shorts/QyoMPLk86Bc?si=Sk0lqNKl43OO1x8W)
## Resultados finales del proyecto

Los datos de FPGA corresponden a la **compilación integrada de entrega** (Quartus Prime Lite
25.1std.0 Build 1129, Cyclone V 5CSEMA5F31C6, `CLOCK_50` restringido a 20 ns). Las latencias y
el uso de CPU son **mediciones en la DE1-SoC**, no estimaciones de Quartus.

### Recursos y cierre de tiempos

| Recurso del SoC integrado | Uso final | Capacidad del dispositivo |
|---|---:|---:|
| ALMs | 4 613 (14 %) | 32 070 |
| Registros | 7 453 | — |
| Memoria en bloque | 1 649 280 bits (41 %), 208 M10K (52 %) | 4 065 280 bits, 397 M10K |
| Bloques DSP | 5 (6 %) | 87 |
| Pines | 234 (51 %) | 457 |

| Módulo propio integrado | ALMs | Registros | M10K | DSP |
|---|---:|---:|---:|---:|
| `audio_dsp_0` | 870,8 | 1 980 | 1 | 3 |
| `remuestreo_0` | 91,4 | 116 | 0 | 2 |

Los dos módulos propios suman 962 ALMs (aprox. 21 % de la lógica) y utilizan los cinco DSP.
`nios_ram` y `shm_ram` reúnen aproximadamente el 95 % de los bits de memoria en bloque usados.
El FIR ocupa 667,4 ALMs y un DSP dentro de `audio_dsp_0`; el remuestreador usa dos DSP para
las multiplicaciones de interpolación.

| Reloj / chequeo de timing | Resultado final |
|---|---:|
| `CLOCK_50` requerido | 50 MHz (20 ns) |
| Fmax de `CLOCK_50` del SoC | 79,92 MHz |
| Setup slack de `CLOCK_50` | +7,487 ns |
| Hold slack de `CLOCK_50` (lento 85 °C / lento 0 °C / rápido 85 °C / rápido 0 °C) | +0,023 / +0,024 / +0,061 / +0,050 ns |
| Reloj DDR3 `afi_clk_write_clk`, setup / hold | +1,730 / +0,143 ns |

Todos los slacks reportados en la compilación final son positivos; el margen mínimo de hold es
pequeño (23 ps). La violación intermedia de −0,066 ns pertenece a una fase previa, no al diseño
de entrega.

### Respuesta y latencias medidas en la placa

El Nios mide con `mtime` a 50 MHz. “Audio nuevo en el DAC” incluye las tramas que ya estaban en
la FIFO del códec. “VGA” significa que el texto llegó al Character Buffer; el monitor lo dibuja
en el siguiente cuadro (hasta 16,7 ms después). El cambio de filtro incluye hasta 10 ms de espera
por el sondeo de SW1–SW0.

| Medición | n | Mínimo | Promedio | Máximo | Requisito |
|---|---:|---:|---:|---:|---:|
| Encendido → música (arranque desde microSD, sin JTAG/UART) | 1 | — | — | 5,77 s | < 10 s |
| Configuración FPGA → HPS listo | 1 | — | — | 2,87 s | — |
| KEY2 play/pausa → respuesta del HPS | 10 | 1,8 ms | 5,6 ms | 10,0 ms | — |
| KEY2 play/pausa → texto escrito al VGA | 10 | 11,8 ms | 46,0 ms | 82,7 ms | < 200 ms |
| Siguiente/anterior → audio nuevo en el DAC | 51 | 10,4 ms | 18,1 ms | 33,5 ms | < 2 s |
| Siguiente/anterior → texto escrito al VGA | 51 | 17,2 ms | 68 ms | 115 ms | < 200 ms |
| Cambio de filtro → audio filtrado en el DAC | 12 | 12,6 ms | 19,3 ms | 26,0 ms | < 100 ms |

La atención de botones desde la ISR hasta el lazo principal tomó 3–7 µs en 45 presiones, sin
rebotes ni IRQ espurias. La latencia de pantalla se prioriza por debajo del servicio de audio:
la interfaz se recompone cada 100 ms y el Nios envía diferencias en bloques pequeños.

### Carga de CPU del audio y decisión de partición

Uso del lazo de audio del Nios medido en la placa con la compilación optimizada `-O2`
(`RelWithDebInfo`). “FIR” es hardware; pasa-banda y eco son filtros de software.

| Tasa de entrada → códec | Remuestreo | Sin filtro | FIR HW | Pasa-banda SW | Eco SW |
|---|---|---:|---:|---:|---:|
| 8 kHz | No se usa | 8 % | 9 % | 12 % | 10 % |
| 16 → 32 kHz | Hardware (C1) | 19 % | 20 % | 27 % | 24 % |
| 44,1 → 48 kHz | Hardware (C1) | 35 % | 36 % | 59 % | 48 % |
| 16 → 32 kHz | Software (SW7) | 42 % | 44 % | 51 % | 47 % |
| 44,1 → 48 kHz | Software (SW7) | 67 % | 72 % | 90 % | 80 % |

A 48 kHz hay 1 041 ciclos de Nios por trama de salida. El peor caso final es el pasa-banda
software con remuestreo C1 a 44,1 kHz: 59 % de CPU, con aproximadamente 41 % de margen; todas
las combinaciones con C1 sonaron limpias. A 44,1 kHz, C1 baja el uso sin filtro de 67 % a 35 %
y el pasa-banda de 90 % a 59 % frente al remuestreo por software.

El costo estimado a partir de las diferencias de CPU es de 250/250/272 ciclos por trama de
entrada para pasa-banda y 125/156/147 para eco (8/16/44,1 kHz). Son estimaciones derivadas del
perfil de CPU, no lecturas directas de un contador de ciclos. El remuestreo por software cuesta
aprox. 333 ciclos por trama de salida a 44,1 kHz y 359 a 16 kHz; C1 quita ese cómputo, aunque el
Nios todavía transfiere cada trama por el bus.

**Lección de optimización:** las primeras mediciones eran con `-O0`: a 44,1 → 48 kHz el
remuestreo por software llegaba a 94 % de CPU y 182 vaciados de FIFO por segundo; C1 todavía
ocupaba cerca de 90 % y no resolvía los underruns. Cambiar a `-O2` redujo el uso antes de atribuir
la mejora al hardware. El acelerador C1 y la optimización juntos cumplen tiempo real con los
filtros seleccionables; C2 (flujo directo entre FIFOs, sin mover tramas por el Nios) queda como
posible mejora, no como requisito pendiente.

### Estabilidad e integración

La sesión final registró 83,3 min de log HPS, 70 min de estados del Nios y 34 min con remuestreo
por software: **cero underruns** en 54 eventos HPS y 843 líneas de estado. Hubo 20 avances
automáticos de pista; cada uno ocurrió a menos de 0,03 s de la duración indicada por el WAV.

La corrección final de la RAM compartida configura `shm_ram` con `OLD_DATA`. Con `DONT_CARE`, una
lectura HPS simultánea a una escritura del Nios podía devolver un valor indefinido y descartar
tramas al calcular el espacio del buffer circular; la lógica del protocolo estaba bien, pero la
garantía de lectura atómica dependía del modo de la M10K. El modo corregido está incluido en la
compilación final y en los resultados de estabilidad anteriores.

### Estimación de potencia

Quartus PowerPlay estima **725,9 mW para la FPGA**: 431,7 mW estáticos, 212,2 mW dinámicos y
82,0 mW de E/S. Al incluir el modelo HPS a 800 MHz, el total estimado es **2 118,8 mW**; el
modelo asigna 1 392,9 mW de potencia dinámica al HPS. Por jerarquía, `audio_dsp_0` estima 7,3 mW
y `remuestreo_0`, 2,2 mW.

Son estimaciones en condiciones típicas a 25 °C, **sin vectores de actividad y con confianza baja**;
no son mediciones de consumo de la placa. El modelo del HPS puede sobrestimar el uso real, pues
el reproductor duerme 10 ms por vuelta. El Nios, en cambio, sondea la FIFO continuamente:
liberar CPU no reduce por sí solo el consumo. El remuestreo en hardware compra margen de tiempo
real por unos 2,2 mW estimados, no ahorro energético.

Capturas del análisis de Quartus y del diseño final:

| Evidencia | Captura |
|---|---|
| Recursos finales por entidad | ![Recursos por entidad](docs/img/quartus_recursos_por_entidad_final.png) |
| Timing multicorner final (incluye slacks de `CLOCK_50`) | ![Timing final](docs/img/quartus_timing_final.png) |
| Flow Summary de la compilación integrada | ![Flow Summary](docs/img/quartus_flow_summary_final.png) |
| Fmax del módulo `audio_dsp` compilado aislado — no corresponde al SoC integrado | ![Fmax aislado de audio_dsp](docs/img/quartus_fmax.png) |
| Estimación PowerPlay, baja confianza | ![Potencia estimada](docs/img/quartus_potencia_resumen.png) |

Para reconstruir el historial de compilaciones por fase, consultar rutas críticas, barridos de
sensibilidad y ampliar el análisis de partición HW/SW, está disponible la bitácora
[`docs/metricas/metricas.tex`](docs/metricas/metricas.tex).

## Formato de las canciones

El HPS corre Linux mínimo para aprovechar el driver MMC y FAT/VFAT del kernel, recorrer la carpeta
de la SD y leer WAV con stdio/POSIX. El parser busca los chunks RIFF `fmt `, `data` y `LIST/INFO`
(el orden de `LIST` y `data` puede variar), y el lector entrega bloques de tramas estéreo
empaquetadas en 32 bits; los WAV mono se duplican a L/R. El playlist ignora archivos inválidos,
ordena las pistas por nombre y admite hasta 32. Así, la tarjeta/archivos quedan en Linux y el
Nios recibe un flujo listo para tiempo real. La [documentación de almacenamiento](docs/storage.md)
explica con más detalle el parser, cómo se manejan archivos corruptos o truncados y las 58 pruebas
del parser y la lista de reproducción.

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
- El eco puede saturar con canciones masterizadas muy fuerte (hasta ~4,5 % de muestras). Una mitigación todavía no aplicada es atenuar también la señal directa:
  `y[n] = (x[n] >> 1) + (y[n-D] >> 1)`. La suma de la entrada y el eco deja de crecer por encima de la amplitud de entrada, a cambio de bajar el nivel seco; sigue usando solo desplazamientos.
  Algo más detallado se puede cnontrar en el siguiente [análisis de filtros con WAV real](docs/verifica/filtros_audio_real.md) presenta los casos
  medidos y explica la compensación de volumen.
- El Nios sondea la FIFO del códec sin dormir: liberar CPU no ahorra energía. Para ahorrar habría que usar `wfi` hasta la interrupción de la FIFO.
- El remuestreo usa la opción C1 (el Nios sigue moviendo cada trama). La opción C2, con el mismo núcleo entre FIFOs y sin el Nios, queda como trabajo futuro.
- La potencia es una estimación sin vectores de simulación (confianza baja según Quartus).

## Documentación adicional

| Documento | Contenido |
|---|---|
| [`docs/puesta-en-marcha.md`](docs/puesta-en-marcha.md) | Secuencia ampliada de bring-up y diagnósticos; el flujo habitual y los fallos más comunes ya están resumidos arriba |
| [`docs/hardware.md`](docs/hardware.md) | Rangos completos de cada esclavo, IRQ, cadena VGA, reloj/pines y detalles del ADC/J15 |
| [`hw/ip/audio_dsp/README.md`](hw/ip/audio_dsp/README.md) | Diagrama RTL, puertos y polaridades, configuración en Component Editor, cableado del conduit y ejemplo de acceso desde Nios |
| [`docs/modulo-remuestreo.md`](docs/modulo-remuestreo.md) | Ecuaciones y precisión Q24, handshake Avalon-ST, latencias del adaptador MM, ondas de simulación y mutaciones detectadas |
| [`docs/interfaz-hps-nios.md`](docs/interfaz-hps-nios.md) | Mapa palabra por palabra de la RAM, estados/transiciones de comandos, eventos, layout de metadatos y reglas de barreras/seqlock |
| [`docs/storage.md`](docs/storage.md) | Diseño del parser RIFF/WAV y playlist, recuperación ante archivos truncados, API de lectura y matriz de pruebas PC/QEMU/placa |
| [`docs/verifica/`](docs/verifica/) | Logs crudos y procedimientos de los testbenches resumidos en la tabla de verificación del README |
| [`docs/metricas/metricas.tex`](docs/metricas/metricas.tex) | Historial de recursos por fase, rutas críticas y análisis extendido de sensibilidad y partición HW/SW |

## Flujo de trabajo Git

- Ramas: `main` (estable), `develop` (integración), `feat/<tema>` (una por funcionalidad).
- Commits en [Conventional Commits](https://www.conventionalcommits.org/es/): `feat:`,
  `fix:`, `docs:`, `test:`, `build:`, `chore:`.
- Los cambios entran a `develop` por *pull request*; los issues describen cada tarea.

## Licencia

Ver [LICENSE](LICENSE).
