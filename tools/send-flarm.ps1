# Sends FLARM sentences from a text file to the display over its USB cable, one second at a time.
# The display must have its demo turned off. Works with any log of NMEA sentences.
param(
  [string]$File = (Join-Path $PSScriptRoot 'sample-flight.nmea'),
  [string]$Port,      # e.g. COM8; found automatically if left out
  [switch]$Loop       # start again at the end, until Ctrl+C
)
$ErrorActionPreference = 'Stop'

if (-not $Port) {
  $found = @(Get-CimInstance Win32_PnPEntity -Filter "PNPDeviceID LIKE 'USB\\VID[_]303A&PID[_]1001%'" |
    ForEach-Object { if ($_.Name -match '\((COM\d+)\)') { $Matches[1] } })
  if ($found.Count -eq 0) { Write-Host 'Display not found. Check the USB cable.'; exit 1 }
  if ($found.Count -gt 1) { Write-Host "Several boards found: $($found -join ', '). Choose one with -Port."; exit 1 }
  $Port = $found[0]
}
if (-not (Test-Path -LiteralPath $File)) { Write-Host "File not found: $File"; exit 1 }

# Some loggers put a time before each sentence, so keep only the part from the $ on.
$lines = @(Get-Content -LiteralPath $File | ForEach-Object { if ($_ -match '\$[A-Z].*') { $Matches[0].Trim() } })
if ($lines.Count -eq 0) { Write-Host 'No sentences in that file.'; exit 1 }
$tick = if ($lines -match '^\$G.RMC,') { '^\$G.RMC,' } else { '^\$PFLAU,' }   # comes once a second

$serial = New-Object System.IO.Ports.SerialPort $Port, 115200
$serial.WriteTimeout = 3000
try { $serial.Open() } catch { Write-Host "Cannot open $Port. Close any serial monitor and try again."; exit 1 }
try {
  Write-Host "Sending to $Port. Press Ctrl+C to stop."
  $clock = [Diagnostics.Stopwatch]::StartNew()
  $second = 0
  do {
    foreach ($line in $lines) {
      if ($line -match $tick) {
        $wait = $second * 1000 - $clock.ElapsedMilliseconds
        if ($wait -gt 0) { Start-Sleep -Milliseconds $wait }
        $serial.DiscardInBuffer()
        $second++
        if ($second % 10 -eq 0) { Write-Host "$second seconds sent" }
      }
      $serial.Write("$line`r`n")
    }
  } while ($Loop)
  Write-Host "Finished after $second seconds. The display shows 'No FLARM data' a few seconds after the last sentence."
} finally { $serial.Close() }
