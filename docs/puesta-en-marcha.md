# Puesta en marcha del sistema completo 

Cómo pasar del repositorio a una canción de la SD sonando, con sus datos en el monitor VGA, y
qué revisar si algo falla. Cada bloque de comandos dice dónde se corre: **[PowerShell]**
(Windows: Quartus, Nios V, JTAG) o **[Ubuntu]** (WSL: Buildroot, ffmpeg).

## Qué corre dónde

```
 microSD ──> HPS (Linux, /usr/bin/reproductor)              FPGA
            lista, metadatos, lectura de los WAV   ┌──────────────────────────────────────────┐
                    │  RAM compartida 64 KiB       │ Nios V (sw/niosv/app/reproductor)         │
                    └──── tramas + comandos ──────>│  filtro SW → audio_dsp (FIR HW, volumen,  │
                    <──── eventos de botones ──────│  MM:SS) → remuestreo → códec WM8731       │
                    ──── metadatos (0x0100) ──────>│  pantalla VGA, botones, SW, potenciómetro │
                                                   └──────────────────────────────────────────┘
```

Sin HPS (sin SD), el Nios muestra "Esperando al HPS". (Durante el desarrollo había una ROM de
prueba, `audio_rom`, para probar el lado FPGA sin Linux; se quitó del sistema final.)

## A. Hardware (una vez por cambio de `.qsys`)

**[PowerShell]**
```powershell
cd C:\Pr2-Empotrados-Reproductor-de-Audio-
powershell -ExecutionPolicy Bypass -File scripts\build-hw.ps1
Select-String -Path hw\quartus\soc_system\synthesis\soc_system.v -Pattern 'vga_|adc_'
```
Deben aparecer `vga_CLK`, `vga_HS`, `vga_VS`, `vga_BLANK`, `vga_SYNC`, `vga_R`, `vga_G`, `vga_B`
(y los cuatro `adc_*`). Si los nombres difieren, corregir `hw/quartus/de1_soc_top.v`.

## B. Programa del Nios y compilación completa

**[PowerShell]**
```powershell
powershell -ExecutionPolicy Bypass -File scripts\build-sw.ps1 sw\niosv\app\reproductor
Select-String -Path build\niosv\reproductor\bsp\system.h -Pattern 'VGA_CHAR'
cd hw\quartus; quartus_sh --flow compile de1_soc; cd ..\..
```
* `system.h` debe tener `VGA_CHAR_0_AVALON_CHAR_BUFFER_SLAVE_BASE 0x50000` y
  `..._CONTROL_SLAVE_BASE 0x30300`. Si el BSP los nombra distinto, el programa usa esas mismas
  direcciones fijas (aviso `#warning` al compilar): no hay que cambiar nada.
* Flow Summary esperado (entrega): 2 PLL (audio y video), 208 M10K, 5 DSP, 234 pines (205 + 29 del VGA).
* Para arrancar sin JTAG, generar el `.rbf` comprimido que carga U-Boot (dentro de `hw\quartus`):
  `quartus_cpf -c -o bitstream_compression=on output_files\de1_soc.sof output_files\soc_system.rbf`.
  `build_de1soc.sh` lo copia a la imagen de la SD.
* Si después solo cambia el software: `build-sw` + `quartus_cdb --update_mif de1_soc` +
  `quartus_asm de1_soc` dentro de `hw\quartus`.

## C. Programa por JTAG y terminal del Nios (depuración)

**[PowerShell]**
```powershell
powershell -ExecutionPolicy Bypass -File scripts\program.ps1
powershell -ExecutionPolicy Bypass -File scripts\terminal.ps1
```
Terminal: `=== Reproductor de audio (Nios V) ===`, `audio_dsp ID = 0x41554431` y cada 5 s una
línea `fs codec ... tramas/s | CPU audio N % | underruns ... | ...`. Los botones y cambios de
filtro imprimen líneas `MED` con las latencias. Sin Linux, el VGA muestra "Esperando al HPS".

Pruebas de los controles, con canciones cargadas desde la SD (sección D):

| Prueba | Qué debe pasar |
|---|---|
| KEY2 | suena la canción; LEDR7 encendido; HEX5–HEX4 muestran el número de canción y el tiempo avanza |
| SW1-SW0 = 01 | pasa-bajos FIR en hardware (1 kHz): suena apagado, sin agudos; LEDR1 |
| SW1-SW0 = 10 / 11 | pasa-banda / eco (software); LEDR2 / LEDR3 |
| Potenciómetro | volumen de silencio a 0 dB (multiplicador GAIN de audio_dsp) |
| SW9-SW8 | nivel del códec: -30, -20, -10, 0 dB (empezar abajo con audífonos) |
| Monitor VGA | pantalla como `docs/verifica/pantalla_ejemplo.txt`, con fuente HPS |

Si el monitor no muestra nada, probar la pantalla sola con `sw\niosv\hw_tests\vga` (ver E).

## D. Linux en la microSD

0. **Una sola vez: SW10 (MSEL) en FPP, `01010`.** SW10 es el bloque de 6 DIP switches por
   **debajo** de la placa (no son los SW0–SW9 de arriba). Con la placa apagada:
   SW10.1 = ON, SW10.2 = OFF, SW10.3 = ON, SW10.4 = OFF, SW10.5 = ON (ON = 0). De fábrica viene
   en AS (`10010`): al encender, la FPGA carga la imagen de fábrica de la EPCS, el HPS la ve en
   "modo usuario", el reproductor escribe en el puente LW, nadie responde y **el HPS se congela**.
   Verificación en U-Boot: `md.l 0xff706000 1` debe dar `0x5_` (msel `01010` en los bits 7:3) y
   un modo ≠ 4 (FPGA vacía) antes de programar; `0x94` es AS con la FPGA ya configurada.
1. **[Ubuntu]** reconstruir la imagen (agrega `/usr/bin/reproductor`, el arranque automático
   y la carpeta `musica`; la partición FAT ahora es de 512 MB):
   ```bash
   /mnt/c/Pr2-Empotrados-Reproductor-de-Audio-/tools/buildroot/build_de1soc.sh
   ```
2. Grabar `build\sdcard_de1soc.img` con Rufus (modo imagen DD) o balenaEtcher.
3. Volver a conectar la microSD a Windows: aparece la unidad **BOOT** con la carpeta `musica`.
   Copiar ahí los WAV (PCM de 16 bits, 8/16/44,1 kHz). Para convertir:
   **[Ubuntu]** `tools/preparar_musica.sh build/fuentes build/musica` (convierte y escribe
   título/artista/álbum según `build/fuentes/canciones.csv`; ver `docs/canciones.csv`). Expulsar
   la unidad.
4. Poner la microSD en la placa, conectar el cable UART (mini-USB) y abrir la consola serie:
   **[PowerShell]** `powershell -ExecutionPolicy Bypass -File scripts\serial.ps1 -Puerto COMx`
   (115200 8N1; guarda el log en `build\logs`; F12 para salir; no seleccionar texto en la
   ventana: eso congela la consola). Encender: U-Boot carga `soc_system.rbf` y configura la
   FPGA, ejecuta `bridge enable` y arranca Linux; luego `reproductor: N canciones ...` y
   `Nios listo (protocolo v2)`. En el VGA: canción 1/N con título, artista, álbum y duración.
   KEY2 reproduce; KEY0/KEY3 cambian de canción. Arranque medido: 5,77 s hasta la música.
5. Solo si la SD no tiene `.rbf` (o para probar otro `.sof`): Linux muestra
   `esperando la FPGA (programar el .sof por JTAG)...`; programar con **[PowerShell]**
   `program.ps1`.

## E. Si algo falla

| Síntoma | Causa probable | Qué revisar |
|---|---|---|
| Monitor "sin señal" | sin reloj de 25 MHz o sin sincronía | `hw_tests/vga`: por JTAG debe leer la resolución `0x003c0050`; si la lee, revisar pines VGA en el `.qsf` y el PLL de video en el Flow Summary (2 PLL) |
| Monitor con señal pero negro | buffer de caracteres no se escribe | `hw_tests/vga` relee la celda escrita; revisar las bases en `system.h` |
| Texto corrido o en diagonal | mapeo fila·128+col distinto | ver la columna de números en `hw_tests/vga` |
| Ruido o cortes en el audio | la FIFO del códec se vacía (lazo lento) | "CPU audio" en la terminal y en la pantalla; bajar `pant_flush(96)` |
| `fs codec` ≠ 8000/32000/48000 | códec en otro modo | `audio_pll_0` debe ser 12,288 MHz (Flow Summary / `.qsys`) |
| UART: no aparece U-Boot | ROM de arranque no lee la SD | probar una microSD de 2–32 GB; revisar que se grabó la imagen completa |
| `no se pudo montar /dev/mmcblk0p1` | kernel sin VFAT o partición dañada | `dmesg | grep mmc`; montar a mano |
| `el Nios no responde` en bucle | `.sof` sin el programa o puente cerrado | terminal JTAG del Nios; `devmem 0xFF200048` debe dar `0x41505232` |
| Se congela justo después de `reproductor: N canciones` | SW10 en AS: el reproductor ve la imagen de fábrica en "modo usuario" | `md.l 0xff706000 1` en U-Boot: `0x94` = AS; poner SW10 en `01010` (paso D.0) |
| `el puente LW no esta visible` | U-Boot no ejecutó `bridge enable` | imagen vieja de U-Boot: escribir `bridge enable` y `run distro_bootcmd` a mano en `=>` |
| U-Boot se queda en `=>` | `bootcmd` vacío (imagen anterior al fragmento `uboot.fragment`) | `bridge enable` y luego `run distro_bootcmd` |
| Linux se cuelga al programar la FPGA | acceso al puente durante la configuración | detener el servicio antes: `/etc/init.d/S90reproductor stop`, programar, `start` |
| Pantalla "Esperando al HPS" con Linux arriba | el HPS no escribe en la RAM compartida | log `/var/log/reproductor.log`; `devmem 0xFF200000` (MAGIC `0x41505232`) |
| Sin título/artista | el WAV no trae LIST/INFO | se usa el nombre `Artista - Titulo.wav` |

## F. Pendientes resueltos para la entrega

* Hold de `CLOCK_50`: la violación de −0,066 ns de las fases 3b/4 se cerró con un
  `set_min_delay` solo para el Fitter en `de1_soc.sdc`. En la compilación de entrega todos los
  slacks son positivos (hold +0,023 ns, setup +7,49 ns). Para revisarlo:
  `quartus_sta -t ..\..\tools\report_hold.tcl` desde `hw\quartus`.
* `audio_rom` quitada del sistema final (`INCLUIR_AUDIO_ROM 0` en `tools/build_soc.tcl`).
* La FPGA se configura desde U-Boot con el `.rbf` (T2.10): el sistema arranca sin JTAG.

Detalle en `docs/metricas/metricas.tex`.
