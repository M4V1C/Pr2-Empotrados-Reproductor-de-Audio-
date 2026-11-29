# Puesta en marcha del sistema completo (P2)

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

Sin HPS (sin SD), el Nios toca el fragmento de la ROM de prueba (`audio_rom`) con datos de
ejemplo en la pantalla. Eso permite probar todo el lado FPGA sin Linux.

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
* Flow Summary esperado: ~2 PLL (audio y video), ~340 M10K con la ROM de prueba, 234 pines (205 + 29 del VGA).
* Si después solo cambia el software: `build-sw` + `quartus_cdb --update_mif de1_soc` +
  `quartus_asm de1_soc` dentro de `hw\quartus`.

## C. Prueba sin Linux (ya se puede hacer)

**[PowerShell]**
```powershell
powershell -ExecutionPolicy Bypass -File scripts\program.ps1
powershell -ExecutionPolicy Bypass -File scripts\terminal.ps1
```
Terminal: `audio_dsp ID = 0x41554431 (ok)`, `ROM de prueba: si`, `Fuente: ROM de prueba` y cada
5 s `fs codec 8000 tramas/s | CPU audio N % | ...`.

| Prueba | Qué debe pasar |
|---|---|
| KEY2 | suena el fragmento; LEDR7 encendido; HEX muestra 01 y el tiempo avanza |
| SW1-SW0 = 01 | pasa-bajos FIR en hardware (1 kHz): suena apagado, sin agudos; LEDR1 |
| SW1-SW0 = 10 / 11 | pasa-banda / eco (software); LEDR2 / LEDR3 |
| Potenciómetro | volumen de silencio a 0 dB (multiplicador GAIN de audio_dsp) |
| SW9-SW8 | nivel del códec: -30, -20, -10, 0 dB (empezar abajo con audífonos) |
| Monitor VGA | pantalla como `docs/verifica/pantalla_ejemplo.txt`, fuente "Fragmento de prueba" |

Si el monitor no muestra nada, probar la pantalla sola con `sw\niosv\hw_tests\vga` (ver E).

## D. Linux en la microSD

1. **[Ubuntu]** reconstruir la imagen (agrega `/usr/bin/reproductor`, el arranque automático
   y la carpeta `musica`; la partición FAT ahora es de 512 MB):
   ```bash
   /mnt/c/Pr2-Empotrados-Reproductor-de-Audio-/tools/buildroot/build_de1soc.sh
   ```
2. Grabar `build\sdcard_de1soc.img` con balenaEtcher.
3. Volver a conectar la microSD a Windows: aparece la unidad **BOOT** con la carpeta `musica`.
   Copiar ahí los WAV (PCM de 16 bits, 8/16/44,1 kHz). Para convertir:
   **[Ubuntu]** `ffmpeg -i cancion.mp3 -ac 2 -ar 44100 -sample_fmt s16 01.wav` (ffmpeg copia
   título, artista y álbum a las etiquetas LIST/INFO del WAV). Expulsar la unidad.
4. Poner la microSD en la placa, conectar el cable UART (mini-USB) y abrir PuTTY en el COM de
   la placa a 115200. Encender: U-Boot, Linux y luego
   `reproductor: N canciones ...` y `esperando la FPGA (programar el .sof por JTAG)...`.
5. **[PowerShell]** `program.ps1`. En la UART: `Nios listo (protocolo v2)`. En el VGA: canción
   1/N con título, artista, álbum y duración. KEY2 reproduce; KEY0/KEY3 cambian de canción.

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
| Linux se cuelga al programar la FPGA | acceso al puente durante la configuración | detener el servicio antes: `/etc/init.d/S90reproductor stop`, programar, `start` |
| Pantalla "Esperando al HPS" con Linux arriba | el HPS no escribe en la RAM compartida | log `/var/log/reproductor.log`; `devmem 0xFF200000` (MAGIC `0x41505232`) |
| Sin título/artista | el WAV no trae LIST/INFO | se usa el nombre `Artista - Titulo.wav` |

## F. Pendientes conocidos

* Violación de hold de −0,066 ns en `CLOCK_50` (compilación de las fases 3b/4): identificar con
  `quartus_sta -t ..\..\tools\report_hold.tcl` desde `hw\quartus`.
* `audio_rom` es temporal: para la entrega final poner `INCLUIR_AUDIO_ROM 0` en
  `tools/build_soc.tcl` (el programa del Nios funciona igual sin ella: queda en "Esperando al
  HPS" hasta que Linux arranque).
* Configurar la FPGA desde U-Boot con un `.rbf` (T2.10) para no depender del JTAG.
