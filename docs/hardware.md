# Hardware del SoC (P2 — integración)

Fuente del sistema: `tools/build_soc.tcl` → `hw/quartus/soc_system.qsys`.
Proyecto Quartus: `hw/quartus/de1_soc.qpf` (tope `de1_soc_top.v`, pines en `de1_soc.qsf`, tiempos en `de1_soc.sdc`).

## Mapa de memoria del Nios V (`cpu.data_manager`)

Las bases son fijas para todo el proyecto: cada fase agrega bloques en
huecos libres sin mover lo existente, así `system.h` no cambia.

| Bloque | Base | Fin | Tamaño | Fase | Estado |
|---|---|---|---|---|---|
| `nios_ram.s1` (código, datos, pila; arranque) | 0x0000_0000 | 0x0001_FFFF | 128 KiB | 1 | hecho |
| RAM compartida `shm_ram.s1` (el `s2` la ve el ARM en 0xFF20_0000) | 0x0002_0000 | 0x0002_FFFF | 64 KiB | 5 | hecho |
| `jtag_uart` | 0x0003_0000 | 0x0003_0007 | 8 B | 1 | hecho |
| `cpu.timer_sw_agent` (mtime/mtimecmp) | 0x0003_0040 | 0x0003_007F | 64 B | 1 | hecho |
| `pio_key` (KEY[3:0], flanco de bajada, IRQ 1) | 0x0003_0080 | 0x0003_008F | 16 B | 2b | hecho |
| `pio_sw` (SW[9:0]) | 0x0003_0090 | 0x0003_009F | 16 B | 2b | hecho |
| `pio_ledr` (LEDR[7:0]) | 0x0003_00A0 | 0x0003_00AF | 16 B | 2b | hecho |
| `audio_0` (FIFO L/R + I²S hacia el WM8731) | 0x0003_0100 | 0x0003_010F | 16 B | 3 | hecho |
| `av_config_0` (I²C del WM8731) | 0x0003_0110 | 0x0003_011F | 16 B | 3 | hecho |
| `adc_0` ADC Controller (LTC2308, potenciómetro en ADC_IN0) | 0x0003_0120 | 0x0003_013F | 32 B | 4 | hecho |
| `remuestreo_0` remuestreador en HW (`hw/ip/remuestreo`, interpolación lineal, opción C1) | 0x0003_0140 | 0x0003_015F | 32 B | cierre | por probar en placa |
| `audio_dsp_0` (FIR, ganancia, MM:SS, 7 seg.) | 0x0003_0200 | 0x0003_02FF | 256 B | 2a | hecho |
| `vga_char_0` control (bit 16 = borrar; +4 = resolución 60×80) | 0x0003_0300 | 0x0003_0307 | 8 B | T2.7 | por probar |
| `cpu.dm_agent` (depuración JTAG) | 0x0004_0000 | 0x0004_FFFF | 64 KiB | 1 | hecho |
| `vga_char_0` buffer de caracteres (80×60, byte = ASCII; dir. = fila·128 + col.) | 0x0005_0000 | 0x0005_1FFF | 8 KiB | T2.7 | por probar |
| ~~`audio_rom`~~ (ROM de prueba de la fase 3b; **quitada** del sistema final, `INCLUIR_AUDIO_ROM 0`) | ~~0x0008_0000~~ | ~~0x0009_FFFF~~ | 128 KiB | 3b | quitada |

`instruction_manager` solo ve `nios_ram.s1` (en 0x0).

## Pantalla VGA (T2.7)

Cadena del University Program (como el `VGA_Subsystem` del DE1-SoC Computer de FPGAcademy,
sin el buffer de píxeles):

```
Nios --Avalon-MM--> vga_char_0 --Avalon-ST--> vga_fifo_0 --------> vga_ctrl_0 --> VGA_* (ADV7123)
                    (clk_50)      30 bits RGB  (50 -> 25 MHz)        (25 MHz)
video_pll_0: 50 MHz -> 25 MHz (reloj de píxel de 640x480 a ~60 Hz) + reset hasta que engancha
```

* `vga_char_0`: matriz de 80×60 caracteres ASCII de 7 bits en M10K; la ROM de fuente (8×8)
  los convierte en píxeles blancos sobre negro (color de 1 bit). La dirección de la celda es
  `{fila[5:0], columna[6:0]}` = fila·128 + columna (verificado en el RTL de la IP:
  `cur_char_position = {y[8:3], x[9:3]}`).
* `vga_fifo_0`: FIFO de doble reloj; el Character Buffer produce píxeles con `clk_50` y el
  controlador los consume a 25 MHz.
* `vga_ctrl_0`: sincronía HS/VS/BLANK y reloj del DAC para 640×480.
* Software: `sw/niosv/src/pantalla.c` (copia en RAM + envío incremental de diferencias),
  `ui.c` (diseño de la pantalla), prueba aislada `sw/niosv/hw_tests/vga`. Vista previa de la
  pantalla: `docs/verifica/pantalla_ejemplo.txt`.
* Pines: tabla del DE1-SoC Computer de FPGAcademy (`VGA_R/G/B[7:0]`, `VGA_CLK`, `VGA_HS`,
  `VGA_VS`, `VGA_BLANK_N`, `VGA_SYNC_N`), 3.3-V LVTTL, corriente mínima.

## IRQ del Nios (`cpu.platform_irq_rx`)

| IRQ | Fuente | Fase |
|---|---|---|
| 0 | `jtag_uart` (bit 16 de `mie`) | 1 |
| 1 | `pio_key` (bit 17 de `mie`) | 2b |

## Flujo de build

```
Windows (PowerShell, raíz del repo):
  powershell -ExecutionPolicy Bypass -File scripts\build-hw.ps1                         # .qsys + HDL + .sopcinfo
  powershell -ExecutionPolicy Bypass -File scripts\build-sw.ps1 sw\niosv\hw_tests\hola  # .elf -> nios_ram.hex
  Quartus -> compilar hw\quartus\de1_soc.qpf -> output_files\de1_soc.sof
  Programmer (.sof en @2) + juart-terminal

Linux (con Quartus 25.1std instalado): scripts/build-hw.sh y scripts/build-sw.sh hacen lo mismo.
```

## Notas de la fase 1 (verificado en la tarjeta, 28-11-2026)

- **El Nios V/m no implementa el CSR `mcycle`** (extensión Zicntr opcional).
  Leerlo provoca una excepción de instrucción ilegal; el `handle_trap` del HAL
  ejecuta `ebreak` y, sin depurador, el CPU queda en un bucle de traps con las
  interrupciones apagadas. Para medir tiempo se usa `mtime`, mapeado en memoria
  en `CPU_TIMER_SW_AGENT_BASE + 0` (64 bits, cuenta a 50 MHz; `mtimecmp` en +8).
- **Salida por la JTAG UART con punteros** (`sw/niosv/hw_tests/hola_ptr`):
  `DATA` en +0 (byte en [7:0]) y `CONTROL` en +4 (`WSPACE` en [31:16]); se
  espera `WSPACE > 0` antes de escribir. Es el patrón para el software del Nios
  (la especificación prohíbe `alt_*` e `IOWR`/`IORD`).
- **Cambiar solo el software** no requiere recompilar todo:
  `quartus_cdb de1_soc -c de1_soc --update_mif` y `quartus_asm de1_soc -c de1_soc`
  reemplazan el contenido de la RAM en el `.sof` en menos de un minuto.
- Programar: `quartus_pgm -c "DE-SoC [USB-1]" -m jtag -o "p;output_files/de1_soc.sof@2"`.
  Terminal: `juart-terminal -c 1 -d 2 -i 0`.

## Conector J15 (ADC, LTC2308) — pinout verificado en la tarjeta

Vista desde arriba, con el botón de encendido (SW1) arriba y la serigrafía
"J15 / ADC CON" abajo. El pin 1 tiene el pad cuadrado (abajo a la derecha).

| Columna izquierda | Columna derecha |
|---|---|
| 10 GND | 9 ADC_IN7 |
| 8 ADC_IN6 | 7 ADC_IN5 |
| 6 ADC_IN4 | 5 ADC_IN3 |
| 4 ADC_IN2 | 3 ADC_IN1 |
| 2 ADC_IN0 | **1 +5 V** (pad cuadrado) |

Verificación (29-11): resistencia de 2 kΩ de pin 1 a pin 2 → canal 0 = 4095;
de pin 10 a pin 2 → canal 0 ≈ 95 (≈ 0 V). **+5 V y GND están en esquinas
opuestas**: en un primer intento se supuso pin 9 = +5 V y pin 10 = GND, y el
cursor del potenciómetro quedó entre +5 V y GND (se calentó; no hubo daño).
Regla: probar pines desconocidos siempre con una resistencia en serie.

Potenciómetro de volumen: +5 V (pin 1) → R1 2 kΩ → pot 10k → GND (pin 10);
cursor → ADC_IN0 (pin 2), con 100 nF a GND en la entrada del ADC.

