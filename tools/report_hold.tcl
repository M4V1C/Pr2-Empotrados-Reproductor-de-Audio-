# Reporta los peores caminos de hold que terminan en CLOCK_50.
# Uso (desde hw\quartus):  quartus_sta -t ..\..\tools\report_hold.tcl
# Salida: output_files\hold_clock50.txt
project_open de1_soc
create_timing_netlist -model slow
read_sdc
update_timing_netlist
report_timing -hold -to_clock CLOCK_50 -npaths 10 -detail full_path \
    -file output_files/hold_clock50.txt
report_timing -hold -to_clock CLOCK_50 -npaths 30 -detail summary \
    -file output_files/hold_clock50_resumen.txt
delete_timing_netlist
project_close
