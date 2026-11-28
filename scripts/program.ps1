# Programa la FPGA de la DE1-SoC con hw\quartus\output_files\de1_soc.sof
# (dispositivo 2 de la cadena JTAG; el 1 es el HPS).
# Uso (cualquier ventana de PowerShell, desde la raiz del repo):
#     powershell -ExecutionPolicy Bypass -File scripts\program.ps1
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\env.ps1"
$Root = Split-Path -Parent $PSScriptRoot
Push-Location (Join-Path $Root 'hw\quartus')
try {
    Invoke-Tool 'quartus_pgm' @('-c', 'DE-SoC [USB-1]', '-m', 'jtag', '-o', 'p;output_files/de1_soc.sof@2')
} finally { Pop-Location }
