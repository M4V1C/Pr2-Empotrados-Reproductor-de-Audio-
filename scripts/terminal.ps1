# Abre la terminal de la JTAG UART del Nios V (dispositivo 2, instancia 0).
# Uso:  powershell -ExecutionPolicy Bypass -File scripts\terminal.ps1
# Salir con Ctrl+C.
. "$PSScriptRoot\env.ps1"
juart-terminal -c 1 -d 2 -i 0
