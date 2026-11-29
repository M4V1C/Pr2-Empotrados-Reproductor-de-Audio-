# serial.ps1 -- Consola serie para la UART del HPS (Linux) de la DE1-SoC.
#
# Reemplaza a PuTTY: muestra todo lo que llega por el puerto COM y, a la vez,
# lo guarda en build\logs\uart_<fecha>.log (con AutoFlush, para poder revisar
# el log mientras corre). Lo que se escribe en el teclado se envia a la placa.
#
# Uso:   powershell -ExecutionPolicy Bypass -File scripts\serial.ps1 [-Puerto COM4] [-Baudios 115200]
# Salir: F12   (Ctrl+C se envia a la placa, como en cualquier terminal serie;
#              F12 no depende de la distribucion del teclado, a diferencia de Ctrl+])
#
# Nota: usa System.IO.Ports, que viene en Windows PowerShell 5.1 (.NET Framework).
# En PowerShell 7 esa clase no esta incluida; por eso se invoca con powershell.exe.
param(
    [string]$Puerto = 'COM4',
    [int]$Baudios = 115200
)
$ErrorActionPreference = 'Stop'

try { Add-Type -AssemblyName System.IO.Ports -ErrorAction SilentlyContinue } catch {}
if (-not ('System.IO.Ports.SerialPort' -as [type])) {
    Write-Host 'System.IO.Ports no esta disponible en esta version de PowerShell.'
    Write-Host 'Ejecutar con:  powershell -ExecutionPolicy Bypass -File scripts\serial.ps1'
    exit 1
}

$raiz = Split-Path -Parent $PSScriptRoot
$dirLog = Join-Path $raiz 'build\logs'
New-Item -ItemType Directory -Force -Path $dirLog | Out-Null
$rutaLog = Join-Path $dirLog ('uart_{0}.log' -f (Get-Date -Format 'yyyyMMdd_HHmmss'))
$log = New-Object System.IO.StreamWriter($rutaLog, $false, (New-Object System.Text.UTF8Encoding($false)))
$log.AutoFlush = $true

# 8 bits de datos, sin paridad, 1 bit de parada, sin control de flujo (8N1)
$p = New-Object System.IO.Ports.SerialPort($Puerto, $Baudios, 'None', 8, 'One')
$p.Handshake = 'None'
$p.Encoding = [System.Text.Encoding]::UTF8
$p.ReadTimeout = 50
try { $p.Open() } catch {
    Write-Host "No se pudo abrir $Puerto : $($_.Exception.Message)"
    Write-Host '(Otro programa lo esta usando, o el numero de COM no es el de "USB Serial Port".)'
    $log.Close(); exit 1
}

Write-Host "== $Puerto a $Baudios 8N1. Log: $rutaLog"
Write-Host '== F12 para salir. Encienda o reinicie la placa.'
[Console]::TreatControlCAsInput = $true
try {
    while ($true) {
        if ($p.BytesToRead -gt 0) {
            $txt = $p.ReadExisting()
            [Console]::Write($txt)
            $log.Write($txt)
        }
        while ([Console]::KeyAvailable) {
            $k = [Console]::ReadKey($true)
            if ($k.Key -eq 'F12') { return }
            switch ($k.Key) {
                'Enter'     { $p.Write("`r") }
                'Backspace' { $p.Write([string][char]0x7F) }
                'UpArrow'   { $p.Write("$([char]27)[A") }
                'DownArrow' { $p.Write("$([char]27)[B") }
                'RightArrow'{ $p.Write("$([char]27)[C") }
                'LeftArrow' { $p.Write("$([char]27)[D") }
                default     { if ($k.KeyChar -ne [char]0) { $p.Write([string]$k.KeyChar) } }
            }
        }
        Start-Sleep -Milliseconds 10
    }
} finally {
    [Console]::TreatControlCAsInput = $false
    $p.Close(); $log.Close()
    Write-Host "`n== Puerto cerrado. Log guardado en $rutaLog"
}
