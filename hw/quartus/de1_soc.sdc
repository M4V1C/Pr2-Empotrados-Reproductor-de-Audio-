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

# VGA (T2.7): el reloj de pixel de 25 MHz sale del PLL de video y
# derive_pll_clocks ya lo crea. Las salidas al DAC ADV7123 cambian con ese
# reloj y el DAC las captura con VGA_CLK, que el controlador genera del
# mismo reloj y viaja junto a los datos: con 40 ns de periodo el margen es
# enorme, asi que no se analizan como las demas E/S lentas.
set_false_path -to [get_ports {VGA_R[*] VGA_G[*] VGA_B[*] VGA_CLK VGA_HS VGA_VS VGA_BLANK_N VGA_SYNC_N}]

# ---------------------------------------------------------------------------------------------
# Hold en la frontera HPS -> FPGA -> shm_ram (sobrerrestriccion SOLO para el Fitter)
#
# tools/report_hold.tcl mostro dos familias de caminos con hold negativo por decenas de ps:
#   1. esquina lenta: flip-flops de salida del puente LW dentro del bloque duro del HPS
#      (hps2fpga_light_weight~FF_*) -> registro de entrada del adaptador de rafaga de shm_ram.
#      El reloj llega ~0,8 ns mas tarde al registro de la FPGA que al flip-flop del HPS (sesgo
#      de la red de reloj del bloque duro) y el dato recorre un camino corto.
#   2. esquina rapida: adaptador de rafaga -> registros de entrada del puerto B de la M10K de
#      shm_ram (portb_datain_reg).
# "Optimize Hold Timing: All Paths" ya esta activo, pero el Fitter se queda corto por su propia
# estimacion (el resultado cambiaba de una compilacion a otra: -0,008 / +0,18 / -0,034 ns).
# Solucion estandar: exigirle al Fitter 0,2 ns de margen extra en esos caminos (set_min_delay
# reemplaza la relacion de hold de 0 ns por 0,2 ns) para que agregue mas retardo de ruteo.
# Solo aplica dentro de quartus_fit: el analisis final (quartus_sta) usa la restriccion real y
# reporta la holgura que quedo. El setup sobra (+7,6 ns), asi que el retardo extra no lo afecta.
# ---------------------------------------------------------------------------------------------
if {$::quartus(nameofexecutable) == "quartus_fit"} {
    set_min_delay 0.2 -from [get_keepers {*fpga_interfaces|hps2fpga_light_weight~FF_*}]
    set_min_delay 0.2 -from [get_keepers {*shm_ram_s2_burst_adapter*}] \
                      -to   [get_keepers {*shm_ram|altsyncram*}]
}
