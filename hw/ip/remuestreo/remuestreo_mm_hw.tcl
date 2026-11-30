# ====================================================================================================
#                ~~~~~ remuestreo_mm para Platform Designer (opcion C1) ~~~~~
#
# Remuestreador por interpolacion lineal en hardware, como periferico Avalon-MM del Nios V.
# Ver el mapa de registros en remuestreo_mm.v y el algoritmo en remuestreo_core.v.
# Se encuentra porque build-hw pasa hw/ip/** en el IP Search Path (como audio_dsp).
#
# Interfaces:
#   clock         clk
#   reset         rst (activo en ALTO)
#   avalon_slave  avs_* : 32 bits, por palabra, 8 palabras (32 bytes), latencia de lectura 0,
#                 waitrequest (siempre 0: asi cada lectura dura exactamente un ciclo y la lectura
#                 de SALIDA avanza la fase una sola vez), sin byteenable
# ====================================================================================================
package require -exact qsys 16.1

set_module_property DESCRIPTION "Remuestreador por interpolacion lineal (fase Q24, 2 multiplicadores) para el reproductor de audio"
set_module_property NAME remuestreo_mm
set_module_property VERSION 1.0
set_module_property INTERNAL false
set_module_property OPAQUE_ADDRESS_MAP true
set_module_property GROUP "Proyecto 2"
set_module_property AUTHOR "Grupo 2 - Sistemas Empotrados CE1113 - 2S2026"
set_module_property DISPLAY_NAME remuestreo_mm
set_module_property INSTANTIATE_IN_SYSTEM_MODULE true
set_module_property EDITABLE true
set_module_property REPORT_TO_TALKBACK false
set_module_property ALLOW_GREYBOX_GENERATION false
set_module_property REPORT_HIERARCHY false

# -----------------------------------------------------------------------------
# Archivos
# -----------------------------------------------------------------------------
add_fileset QUARTUS_SYNTH QUARTUS_SYNTH "" ""
set_fileset_property QUARTUS_SYNTH TOP_LEVEL remuestreo_mm
set_fileset_property QUARTUS_SYNTH ENABLE_RELATIVE_INCLUDE_PATHS false
set_fileset_property QUARTUS_SYNTH ENABLE_FILE_OVERWRITE_MODE false
add_fileset_file remuestreo_mm.v   VERILOG PATH remuestreo_mm.v TOP_LEVEL_FILE
add_fileset_file remuestreo_core.v VERILOG PATH remuestreo_core.v

add_fileset SIM_VERILOG SIM_VERILOG "" ""
set_fileset_property SIM_VERILOG TOP_LEVEL remuestreo_mm
set_fileset_property SIM_VERILOG ENABLE_RELATIVE_INCLUDE_PATHS false
set_fileset_property SIM_VERILOG ENABLE_FILE_OVERWRITE_MODE false
add_fileset_file remuestreo_mm.v   VERILOG PATH remuestreo_mm.v
add_fileset_file remuestreo_core.v VERILOG PATH remuestreo_core.v

# -----------------------------------------------------------------------------
# clock y reset
# -----------------------------------------------------------------------------
add_interface clock clock end
set_interface_property clock clockRate 0
set_interface_property clock ENABLED true
add_interface_port clock clk clk Input 1

add_interface reset reset end
set_interface_property reset associatedClock clock
set_interface_property reset synchronousEdges DEASSERT
set_interface_property reset ENABLED true
add_interface_port reset rst reset Input 1

# -----------------------------------------------------------------------------
# avalon_slave
# -----------------------------------------------------------------------------
add_interface avalon_slave avalon end
set_interface_property avalon_slave addressUnits WORDS
set_interface_property avalon_slave associatedClock clock
set_interface_property avalon_slave associatedReset reset
set_interface_property avalon_slave bitsPerSymbol 8
set_interface_property avalon_slave burstOnBurstBoundariesOnly false
set_interface_property avalon_slave burstcountUnits WORDS
set_interface_property avalon_slave explicitAddressSpan 0
set_interface_property avalon_slave holdTime 0
set_interface_property avalon_slave linewrapBursts false
set_interface_property avalon_slave maximumPendingReadTransactions 0
set_interface_property avalon_slave maximumPendingWriteTransactions 0
set_interface_property avalon_slave readLatency 0
set_interface_property avalon_slave readWaitTime 0
set_interface_property avalon_slave setupTime 0
set_interface_property avalon_slave timingUnits Cycles
set_interface_property avalon_slave writeWaitTime 0
set_interface_property avalon_slave ENABLED true

add_interface_port avalon_slave avs_address     address     Input  3
add_interface_port avalon_slave avs_read        read        Input  1
add_interface_port avalon_slave avs_readdata    readdata    Output 32
add_interface_port avalon_slave avs_write       write       Input  1
add_interface_port avalon_slave avs_writedata   writedata   Input  32
add_interface_port avalon_slave avs_waitrequest waitrequest Output 1
set_interface_assignment avalon_slave embeddedsw.configuration.isFlash 0
set_interface_assignment avalon_slave embeddedsw.configuration.isMemoryDevice 0
set_interface_assignment avalon_slave embeddedsw.configuration.isNonVolatileStorage 0
set_interface_assignment avalon_slave embeddedsw.configuration.isPrintableDevice 0
