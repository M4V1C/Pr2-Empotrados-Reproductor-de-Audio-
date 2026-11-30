# =====================================================================
# tools/build_soc.tcl -- Descripcion del SoC en Platform Designer
# Proyecto II CE-1113: reproductor de audio sobre DE1-SoC
#
# Este script ES la fuente del sistema: soc_system.qsys se regenera
# desde aqui (qsys-script), asi que los cambios se hacen en este archivo
# y no a mano en la GUI. Uso (lo llama scripts/build-hw.sh):
#     cd hw/quartus && qsys-script --script=../../tools/build_soc.tcl
#
# Fase 1: Nios V/m + RAM on-chip + JTAG UART.
# Fase 2a: audio_dsp (modulo propio de P1: FIR, ganancia, MM:SS y 7 segmentos).
# Fase 2b: PIO de KEY (IRQ por flanco), SW y LEDR.
# Fase 3: audio (WM8731): reloj de audio, IP de Audio y Audio/Video Config.
# Fase 5: HPS (ARM) + RAM compartida de doble puerto (puente ligero).
# Las fases siguientes agregan bloques al final, SIN mover las bases ya
# asignadas (ver docs/hardware.md), para que system.h no cambie.
# =====================================================================
package require -exact qsys 25.1

create_system soc_system
set_project_property DEVICE_FAMILY {Cyclone V}
set_project_property DEVICE        {5CSEMA5F31C6}

# ---------------------------------------------------------------------
# Reloj y reset del lado FPGA (50 MHz desde CLOCK_50)
# clock_source no genera reloj: solo lo recibe del tope y lo reparte.
# Su reset de entrada (reset_n) pasa por un reset controller que lo
# sincroniza con clk: se activa de inmediato y se libera en un flanco.
# ---------------------------------------------------------------------
add_instance clk_50 clock_source
set_instance_parameter_value clk_50 clockFrequency      50000000
set_instance_parameter_value clk_50 clockFrequencyKnown 1
set_instance_parameter_value clk_50 resetSynchronousEdges DEASSERT

# ---------------------------------------------------------------------
# CPU: Nios V/m (RV32IA, sin cache, pipeline simple)
# ---------------------------------------------------------------------
add_instance cpu intel_niosv_m
set_instance_parameter_value cpu resetSlave  {nios_ram.s1}
set_instance_parameter_value cpu resetOffset 0
set_instance_parameter_value cpu enableDebug 1

# ---------------------------------------------------------------------
# RAM del Nios: 128 KiB de M10K (codigo + datos + pila)
# Se inicializa en la compilacion con nios_ram.hex (imagen del .elf),
# por eso el Nios arranca solo al configurar la FPGA.
# ---------------------------------------------------------------------
add_instance nios_ram altera_avalon_onchip_memory2
set_instance_parameter_value nios_ram memorySize   131072
set_instance_parameter_value nios_ram dataWidth    32
set_instance_parameter_value nios_ram dualPort     0
set_instance_parameter_value nios_ram writable     1
set_instance_parameter_value nios_ram initMemContent        1
set_instance_parameter_value nios_ram useNonDefaultInitFile 1
set_instance_parameter_value nios_ram initializationFileName {nios_ram.hex}

# ---------------------------------------------------------------------
# JTAG UART: stdout/stdin del Nios por el cable USB-Blaster II
# ---------------------------------------------------------------------
add_instance jtag_uart altera_avalon_jtag_uart

# ---- Reloj y reset a todos ----
foreach m {cpu jtag_uart} {
    add_connection clk_50.clk       $m.clk
    add_connection clk_50.clk_reset $m.reset
}
add_connection clk_50.clk       nios_ram.clk1
add_connection clk_50.clk_reset nios_ram.reset1

# ---- Avalon-MM: quien (manager) ve a quien (agent) y en que direccion ----
add_connection cpu.instruction_manager nios_ram.s1
add_connection cpu.data_manager        nios_ram.s1
add_connection cpu.data_manager        jtag_uart.avalon_jtag_slave
add_connection cpu.data_manager        cpu.timer_sw_agent
add_connection cpu.data_manager        cpu.dm_agent

# Mapa de memoria (fijo para todo el proyecto; ver docs/hardware.md)
set_connection_parameter_value cpu.instruction_manager/nios_ram.s1     baseAddress 0x00000000
set_connection_parameter_value cpu.data_manager/nios_ram.s1            baseAddress 0x00000000
set_connection_parameter_value cpu.data_manager/jtag_uart.avalon_jtag_slave baseAddress 0x00030000
set_connection_parameter_value cpu.data_manager/cpu.timer_sw_agent     baseAddress 0x00030040
set_connection_parameter_value cpu.data_manager/cpu.dm_agent           baseAddress 0x00040000

# ---- Interrupciones: platform_irq_rx es el receptor de IRQ del Nios ----
add_connection cpu.platform_irq_rx jtag_uart.irq
set_connection_parameter_value cpu.platform_irq_rx/jtag_uart.irq irqNumber 0

# ---- Exportar al tope: se vuelven puertos de soc_system ----
add_interface clk   clock sink
set_interface_property clk   EXPORT_OF clk_50.clk_in
add_interface reset reset sink
set_interface_property reset EXPORT_OF clk_50.clk_in_reset

# ---------------------------------------------------------------------
# Fase 2a: audio_dsp (hw/ip/audio_dsp, componente propio del grupo)
# Requiere hw/ip en el IP Search Path (build-hw lo pasa con --search-path).
# Esclavo Avalon de 256 B (64 palabras) -> base alineada a 256 B.
# Su reset es activo en alto: Platform Designer adapta la polaridad solo.
# ---------------------------------------------------------------------
add_instance audio_dsp_0 audio_dsp
add_connection clk_50.clk       audio_dsp_0.clock
add_connection clk_50.clk_reset audio_dsp_0.reset
add_connection cpu.data_manager audio_dsp_0.avalon_slave
set_connection_parameter_value cpu.data_manager/audio_dsp_0.avalon_slave baseAddress 0x00030200

# Conduit de los displays -> puertos audio_dsp_hex_hex0..hex5 de soc_system
add_interface audio_dsp_hex conduit end
set_interface_property audio_dsp_hex EXPORT_OF audio_dsp_0.hex

# ---------------------------------------------------------------------
# Remuestreador en hardware (hw/ip/remuestreo, opcion C1; fix/cierre-soc)
# El Nios V/m (RV32I, sin multiplicador) no alcanzaba a interpolar 44,1 -> 48 kHz en
# tiempo real (94 % de CPU medido). remuestreo_mm hace los dos productos por trama en
# bloques DSP; el Nios solo escribe entradas y lee salidas. Ver docs/metricas/metricas.tex.
# Esclavo de 32 B (8 palabras) en 0x30140 (hueco libre despues del ADC).
# ---------------------------------------------------------------------
add_instance remuestreo_0 remuestreo_mm
add_connection clk_50.clk       remuestreo_0.clock
add_connection clk_50.clk_reset remuestreo_0.reset
add_connection cpu.data_manager remuestreo_0.avalon_slave
set_connection_parameter_value cpu.data_manager/remuestreo_0.avalon_slave baseAddress 0x00030140

# ---------------------------------------------------------------------
# Fase 2b: PIO (altera_avalon_pio). Registros (offset en bytes):
#   +0x0 data  +0x4 direction  +0x8 interruptmask  +0xC edgecapture
# ---------------------------------------------------------------------
# KEY[3:0]: entrada, captura de flanco de BAJADA (los KEY son activos en
# bajo: presionar = 1 -> 0). IRQ por flanco: irq = |(edgecapture & mask).
# bitClearingEdgeCapReg: escribir 1 en un bit de edgecapture borra solo
# ese bit (no se pierden flancos de otros botones al limpiar).
add_instance pio_key altera_avalon_pio
set_instance_parameter_value pio_key direction             {Input}
set_instance_parameter_value pio_key width                 4
set_instance_parameter_value pio_key captureEdge           1
set_instance_parameter_value pio_key edgeType              {FALLING}
set_instance_parameter_value pio_key generateIRQ           1
set_instance_parameter_value pio_key irqType               {EDGE}
set_instance_parameter_value pio_key bitClearingEdgeCapReg 1

# SW[9:0]: entrada simple, se lee por sondeo (cambio de filtro < 100 ms)
add_instance pio_sw altera_avalon_pio
set_instance_parameter_value pio_sw direction {Input}
set_instance_parameter_value pio_sw width     10

# LEDR[7:0]: salida (estado del reproductor y filtro activo).
# LEDR[9:8] siguen siendo diagnostico en hardware (latido y POR).
add_instance pio_ledr altera_avalon_pio
set_instance_parameter_value pio_ledr direction  {Output}
set_instance_parameter_value pio_ledr width      8
set_instance_parameter_value pio_ledr resetValue 0

foreach m {pio_key pio_sw pio_ledr} {
    add_connection clk_50.clk       $m.clk
    add_connection clk_50.clk_reset $m.reset
    add_connection cpu.data_manager $m.s1
}
set_connection_parameter_value cpu.data_manager/pio_key.s1  baseAddress 0x00030080
set_connection_parameter_value cpu.data_manager/pio_sw.s1   baseAddress 0x00030090
set_connection_parameter_value cpu.data_manager/pio_ledr.s1 baseAddress 0x000300A0

# IRQ 1 -> bit 17 de mie (las IRQ de plataforma empiezan en el bit 16)
add_connection cpu.platform_irq_rx pio_key.irq
set_connection_parameter_value cpu.platform_irq_rx/pio_key.irq irqNumber 1

# Conduits -> puertos key_export, sw_export, ledr_export de soc_system
add_interface key  conduit end
set_interface_property key  EXPORT_OF pio_key.external_connection
add_interface sw   conduit end
set_interface_property sw   EXPORT_OF pio_sw.external_connection
add_interface ledr conduit end
set_interface_property ledr EXPORT_OF pio_ledr.external_connection

# ---------------------------------------------------------------------
# Fase 3: audio (IP del University Program, ip/altera/university_program)
#
# Reloj maestro del codec (MCLK = AUD_XCK): 12,288 MHz = 256 x 48 kHz, con
# el WM8731 en modo NORMAL: 8, 32 y 48 kHz exactos, cambiando R8 en tiempo
# de ejecucion. 16 kHz no existe en el WM8731 (se reproduce a 32 kHz, x2) y
# 44,1 kHz necesita otro MCLK (11,2896 MHz): esas canciones las remuestrea
# el HPS a 48 kHz.
# Historia: en la fase 3 se uso 12,000 MHz en modo USB (cubria 44,1 kHz).
# En ese modo BCLK = MCLK = 12 MHz, y la IP de audio, que MUESTREA BCLK con
# clk_50 (sincronizador + detector de flanco + registro de salida, ~40-60 ns
# de retardo), no alcanza a poner cada bit antes del flanco en que el codec
# lo lee (41,7 ns): bits corridos y musica distorsionada (prueba de la fase
# 3b/4 con SW7). En modo normal BCLK = MCLK/4 = 3,072 MHz: 163 ns por medio
# periodo, margen de sobra.
# ---------------------------------------------------------------------
add_instance audio_pll_0 altera_up_avalon_audio_pll
set_instance_parameter_value audio_pll_0 gui_refclk     50.0
set_instance_parameter_value audio_pll_0 audio_clk_freq 12.288
add_connection clk_50.clk       audio_pll_0.ref_clk
add_connection clk_50.clk_reset audio_pll_0.ref_reset
add_interface audio_clk clock source
set_interface_property audio_clk EXPORT_OF audio_pll_0.audio_clk

# IP de Audio: FIFO de 128 muestras por canal + serializador I2S.
# El codec es MAESTRO del bus de audio (genera BCLK y LRCK desde MCLK);
# este IP es esclavo y muestrea BCLK/LRCK con el reloj del sistema, por
# eso va en clk_50 (sin cruce de dominios en el bus Avalon).
# Solo salida (audio_in = 0): no se usa el ADC del codec.
add_instance audio_0 altera_up_avalon_audio
set_instance_parameter_value audio_0 avalon_bus_type {Memory Mapped}
set_instance_parameter_value audio_0 audio_in  0
set_instance_parameter_value audio_0 audio_out 1
set_instance_parameter_value audio_0 dw        16
add_connection clk_50.clk       audio_0.clk
add_connection clk_50.clk_reset audio_0.reset
add_connection cpu.data_manager audio_0.avalon_audio_slave
set_connection_parameter_value cpu.data_manager/audio_0.avalon_audio_slave baseAddress 0x00030100
add_interface audio conduit end
set_interface_property audio EXPORT_OF audio_0.external_interface

# Audio/Video Config: al salir de reset escribe por I2C los registros del
# WM8731 (eai = auto-inicializar). Formato "Left Justified", el que usa
# la IP de Audio. Por su bus Avalon el Nios puede escribir cualquier
# registro del codec despues (frecuencia de muestreo, volumen).
add_instance av_config_0 altera_up_avalon_audio_and_video_config
set_instance_parameter_value av_config_0 device        {On-Board Peripherals}
set_instance_parameter_value av_config_0 board         {DE1-SoC}
set_instance_parameter_value av_config_0 eai           1
set_instance_parameter_value av_config_0 dac_enable    1
set_instance_parameter_value av_config_0 data_format   {Left Justified}
set_instance_parameter_value av_config_0 bit_length    16
set_instance_parameter_value av_config_0 sampling_rate {48 kHz}
add_connection clk_50.clk       av_config_0.clk
add_connection clk_50.clk_reset av_config_0.reset
add_connection cpu.data_manager av_config_0.avalon_av_config_slave
set_connection_parameter_value cpu.data_manager/av_config_0.avalon_av_config_slave baseAddress 0x00030110
add_interface av_config conduit end
set_interface_property av_config EXPORT_OF av_config_0.external_interface

# ---------------------------------------------------------------------
# Fase 5: HPS (Cortex-A9 + DDR3 + SD + UART) y RAM compartida HPS <-> Nios
# ---------------------------------------------------------------------
# El HPS es un bloque duro del chip: Platform Designer solo lo configura
# (DDR3, pines de sus perifericos, puentes hacia la FPGA). Sus parametros
# para la DE1-SoC estan en tools/hps_de1soc.tcl.
add_instance hps_0 altera_hps
# qsys-script no informa la ruta del script ([info script] devuelve "."),
# asi que se busca el archivo relativo a la carpeta de trabajo, que los
# scripts build-hw fijan en hw/quartus.
source ../../tools/hps_de1soc.tcl

add_interface memory conduit end
set_interface_property memory EXPORT_OF hps_0.memory
add_interface hps_io conduit end
set_interface_property hps_io EXPORT_OF hps_0.hps_io

# Relojes de los puertos AXI HPS<->FPGA: el reloj del sistema (50 MHz)
foreach c {h2f_axi_clock f2h_axi_clock h2f_lw_axi_clock} {
    add_connection clk_50.clk hps_0.$c
}

# RAM compartida: 64 KiB de doble puerto, un solo reloj.
#   s1 -> Nios (data_manager) en 0x0002_0000          -> SHM_RAM_BASE
#   s2 -> HPS por el puente LIGERO (h2f_lw) en 0x0000  -> 0xFF20_0000 en el ARM
# Cada puerto tiene su propio camino a los M10K: el Nios y el ARM acceden
# a la vez sin arbitraje (contrato: sw/common/shm_protocol.h).
add_instance shm_ram altera_avalon_onchip_memory2
set_instance_parameter_value shm_ram memorySize          65536
set_instance_parameter_value shm_ram dataWidth           32
set_instance_parameter_value shm_ram dualPort            1
set_instance_parameter_value shm_ram singleClockOperation 1
set_instance_parameter_value shm_ram writable            1
set_instance_parameter_value shm_ram initMemContent      0
# Lectura durante escritura entre puertos: OLD_DATA. Con DONT_CARE (el valor por defecto), si
# el Nios escribe una palabra (p. ej. RING_RD) en el mismo ciclo en que el HPS la lee, el HPS
# recibe un valor indefinido. El protocolo supone palabras de 32 bits atomicas: un RING_RD
# basura hacia que el HPS calculara menos espacio libre, recortara un bloque y perdiera
# tramas, y la cancion nunca llegaba a total_frames (no habia avance automatico). Con
# OLD_DATA la lectura devuelve el valor anterior completo. La M10K de Cyclone V lo admite
# entre puertos solo con un reloj (singleClockOperation 1).
set_instance_parameter_value shm_ram readDuringWriteMode OLD_DATA
add_connection clk_50.clk       shm_ram.clk1
add_connection clk_50.clk_reset shm_ram.reset1
add_connection cpu.data_manager          shm_ram.s1
add_connection hps_0.h2f_lw_axi_master   shm_ram.s2
set_connection_parameter_value cpu.data_manager/shm_ram.s1        baseAddress 0x00020000
set_connection_parameter_value hps_0.h2f_lw_axi_master/shm_ram.s2 baseAddress 0x00000000

# ----------------------------------------------------------------------
# Fase 4: ADC Controller (potenciometro de volumen)
# La DE1-SoC rev. F trae un LTC2308 (8 canales, 12 bits, 0..4,096 V) en
# lugar del AD7928 de las revisiones A-E; la misma IP maneja ambos.
# Registros (palabras): leer [k] = canal k en [11:0] ([15] = dato nuevo
# en modo automatico); escribir [0] = convertir los 8 canales una vez;
# escribir [1] bit 0 = modo automatico (convierte sin parar).
# 3 bits de direccion -> 8 palabras = 32 B: 0x30120..0x3013F.
# ----------------------------------------------------------------------
add_instance adc_0 altera_up_avalon_adc
set_instance_parameter_value adc_0 board     {DE1-SoC}
set_instance_parameter_value adc_0 board_rev {F or newer}
set_instance_parameter_value adc_0 sclk_freq 12.5
set_instance_parameter_value adc_0 numch_    8
add_connection clk_50.clk       adc_0.clk
add_connection clk_50.clk_reset adc_0.reset
add_connection cpu.data_manager adc_0.adc_slave
set_connection_parameter_value cpu.data_manager/adc_0.adc_slave baseAddress 0x00030120
add_interface adc conduit end
set_interface_property adc EXPORT_OF adc_0.external_interface

# ----------------------------------------------------------------------
# Pantalla VGA (T2.7): texto de 80 x 60 caracteres en un monitor 640x480
# (IP de video del University Program; misma cadena que el VGA_Subsystem
# del DE1-SoC Computer de FPGAcademy, sin el buffer de pixeles).
#
#   Nios --Avalon-MM--> vga_char_0 --Avalon-ST--> vga_fifo_0 --> vga_ctrl_0 --> pines VGA
#                        (clk_50)     (pixeles)    (50 -> 25 MHz)  (25 MHz)
#
# * vga_char_0 (Character Buffer for VGA Display): guarda 80x60 codigos
#   ASCII de 7 bits en M10K (1 byte por caracter; direccion = fila*128 +
#   columna) y los convierte en pixeles con una ROM de fuente de 8x8. Saca
#   un flujo de pixeles RGB de 30 bits (10 bits por color).
#   Registro de control (+0): bit 16 = borrar pantalla (se pone solo en 0
#   al terminar; al salir de reset ya arranca borrando).
# * vga_fifo_0 (Dual-Clock FIFO): cruza el flujo del dominio de 50 MHz al
#   reloj de pixel de 25 MHz.
# * vga_ctrl_0 (VGA Controller): genera HS, VS, BLANK y el reloj del DAC
#   ADV7123 de la tarjeta; pide un pixel por ciclo de 25 MHz.
# * video_pll_0: PLL de video del UP; de 50 MHz saca el reloj de pixel de
#   25 MHz (640x480 a ~60 Hz) y un reset que dura hasta que el PLL enganche.
# ----------------------------------------------------------------------
add_instance video_pll_0 altera_up_avalon_video_pll
set_instance_parameter_value video_pll_0 gui_refclk      50.0
set_instance_parameter_value video_pll_0 video_in_clk_en false
set_instance_parameter_value video_pll_0 vga_clk_en      true
set_instance_parameter_value video_pll_0 lcd_clk_en      false
set_instance_parameter_value video_pll_0 gui_resolution  {VGA 640x480}
add_connection clk_50.clk       video_pll_0.ref_clk
add_connection clk_50.clk_reset video_pll_0.ref_reset

add_instance vga_char_0 altera_up_avalon_video_character_buffer_with_dma
set_instance_parameter_value vga_char_0 vga_device          {On-board VGA DAC}
set_instance_parameter_value vga_char_0 enable_transparency false
set_instance_parameter_value vga_char_0 color_bits          {1-bit}
set_instance_parameter_value vga_char_0 resolution          {80 x 60}
add_connection clk_50.clk       vga_char_0.clk
add_connection clk_50.clk_reset vga_char_0.reset
add_connection cpu.data_manager vga_char_0.avalon_char_buffer_slave
add_connection cpu.data_manager vga_char_0.avalon_char_control_slave
set_connection_parameter_value cpu.data_manager/vga_char_0.avalon_char_buffer_slave  baseAddress 0x00050000
set_connection_parameter_value cpu.data_manager/vga_char_0.avalon_char_control_slave baseAddress 0x00030300

add_instance vga_fifo_0 altera_up_avalon_video_dual_clock_buffer
set_instance_parameter_value vga_fifo_0 color_bits   10
set_instance_parameter_value vga_fifo_0 color_planes 3
add_connection clk_50.clk                 vga_fifo_0.clock_stream_in
add_connection clk_50.clk_reset           vga_fifo_0.reset_stream_in
add_connection video_pll_0.vga_clk        vga_fifo_0.clock_stream_out
add_connection video_pll_0.reset_source   vga_fifo_0.reset_stream_out
add_connection vga_char_0.avalon_char_source vga_fifo_0.avalon_dc_buffer_sink

add_instance vga_ctrl_0 altera_up_avalon_video_vga_controller
set_instance_parameter_value vga_ctrl_0 board          {DE1-SoC}
set_instance_parameter_value vga_ctrl_0 device         {VGA Connector}
set_instance_parameter_value vga_ctrl_0 resolution     {VGA 640x480}
set_instance_parameter_value vga_ctrl_0 underflow_flag false
add_connection video_pll_0.vga_clk      vga_ctrl_0.clk
add_connection video_pll_0.reset_source vga_ctrl_0.reset
add_connection vga_fifo_0.avalon_dc_buffer_source vga_ctrl_0.avalon_vga_sink
add_interface vga conduit end
set_interface_property vga EXPORT_OF vga_ctrl_0.external_interface

# ----------------------------------------------------------------------
# Fase 3b (TEMPORAL): ROM de audio de prueba, 128 KiB
# Guarda un fragmento real de una cancion (8 kHz mono 16 bits, ~8 s)
# para probar la cadena Nios -> IP de Audio -> WM8731 con musica antes de
# tener el HPS leyendo la SD. writable 0 la convierte en ROM: Quartus la
# llena en la compilacion con audio_rom.hex (tools/wav2hex.py).
# Se quita del sistema final (la especificacion no admite componentes sin
# funcion justificada): basta poner INCLUIR_AUDIO_ROM en 0.
# Sistema final (fix/cierre-soc): QUITADA. Liberaba 128 KiB de M10K y solo
# servia para probar sin Linux. Sin ella, el Nios muestra "Esperando al HPS"
# hasta que Linux escribe la firma en la RAM compartida (el codigo de la ROM
# en main.c queda bajo #ifdef AUDIO_ROM_BASE y no se compila).
# ----------------------------------------------------------------------
set INCLUIR_AUDIO_ROM 0
if {$INCLUIR_AUDIO_ROM} {
    add_instance audio_rom altera_avalon_onchip_memory2
    set_instance_parameter_value audio_rom memorySize             131072
    set_instance_parameter_value audio_rom dataWidth              32
    set_instance_parameter_value audio_rom dualPort               0
    set_instance_parameter_value audio_rom writable               0
    set_instance_parameter_value audio_rom initMemContent         1
    set_instance_parameter_value audio_rom useNonDefaultInitFile  1
    set_instance_parameter_value audio_rom initializationFileName {audio_rom.hex}
    add_connection clk_50.clk       audio_rom.clk1
    add_connection clk_50.clk_reset audio_rom.reset1
    add_connection cpu.data_manager audio_rom.s1
    set_connection_parameter_value cpu.data_manager/audio_rom.s1 baseAddress 0x00080000
}

save_system soc_system.qsys
