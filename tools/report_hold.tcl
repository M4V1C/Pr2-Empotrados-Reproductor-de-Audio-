# Reporta los peores caminos de hold que terminan en CLOCK_50, en las dos esquinas
# donde el hold es mas critico: lenta (85 C) y rapida (0 C).
# Uso (desde hw\quartus):  quartus_sta -t ..\..\tools\report_hold.tcl
# Salida: output_files\hold_clock50*.txt (lenta) y output_files\hold_clock50_rapida*.txt
project_open de1_soc
foreach {modelo sufijo} {slow "" fast "_rapida"} {
    create_timing_netlist -model $modelo
    read_sdc
    update_timing_netlist
    report_timing -hold -to_clock CLOCK_50 -npaths 10 -detail full_path \
        -file output_files/hold_clock50${sufijo}.txt
    report_timing -hold -to_clock CLOCK_50 -npaths 30 -detail summary \
        -file output_files/hold_clock50${sufijo}_resumen.txt
    delete_timing_netlist
}
project_close
