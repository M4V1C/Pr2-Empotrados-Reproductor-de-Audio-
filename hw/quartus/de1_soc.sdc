# =====================================================================
# de1_soc.sdc -- Restricciones de tiempo (Synopsys Design Constraints)
# =====================================================================

# Reloj de la placa: 50 MHz -> periodo de 20 ns
create_clock -name CLOCK_50 -period 20.000 [get_ports {CLOCK_50}]

# Reloj del JTAG (lo usan la JTAG UART y el modulo de depuracion del Nios).
# Lo maneja el USB-Blaster II; se restringe a 30 MHz y se declara
# asincrono respecto a CLOCK_50: los IP ya cruzan ese dominio con
# sincronizadores, asi que no tiene sentido analizar rutas entre ambos.
create_clock -name altera_reserved_tck -period 33.333 [get_ports {altera_reserved_tck}]
set_clock_groups -asynchronous -group [get_clocks {altera_reserved_tck}]

# Relojes derivados de PLL (fase 3: reloj del codec) e incertidumbre
derive_pll_clocks
derive_clock_uncertainty

# Entradas y salidas lentas y asincronas: botones e interruptores (humanos), LED y displays.
# No tienen relacion de fase con CLOCK_50; se sincronizan dentro.
set_false_path -from [get_ports {KEY[*]}]
set_false_path -from [get_ports {SW[*]}]
set_false_path -to   [get_ports {LEDR[*]}]
set_false_path -to   [get_ports {HEX*}]

# Fase 3: audio. El reloj de MCLK (AUD_XCK) sale del PLL: derive_pll_clocks
# ya lo crea. BCLK/LRCK/DATA del codec son lentos (<= 3 MHz) y la IP de
# Audio los muestrea con CLOCK_50 detectando flancos; el I2C es de ~100 kHz.
set_false_path -from [get_ports {AUD_BCLK AUD_DACLRCK}]
set_false_path -to   [get_ports {AUD_XCK AUD_DACDAT FPGA_I2C_SCLK FPGA_I2C_SDAT}]
set_false_path -from [get_ports {FPGA_I2C_SDAT}]

# ADC LTC2308 (fase 4): SCLK de 12,5 MHz lo genera la propia IP dividiendo
# CLOCK_50 (4 ciclos por bit), y la IP muestrea DOUT varios ciclos despues
# del flanco de SCLK. Las relaciones son de varios periodos de CLOCK_50, no
# de uno: se excluyen del analisis como las demas E/S lentas.
set_false_path -to   [get_ports {ADC_SCLK ADC_CS_N ADC_DIN}]
set_false_path -from [get_ports {ADC_DOUT}]
