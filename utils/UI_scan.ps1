<#
  UI_scan.ps1 - ESP_desk UI scan over UART
  ------------------------------------------------------------------
  Flow:
    cn:esp -> bk:esp        bind
    every IntervalMs:
      su:<i>                show/load UI i
      cn:ram                print PSRAM BEFORE unloading (peak)
      ul:n,ui,<i>           unload every non-pinned resource except ui i
    After the scan the script waits for Enter so the last page can be inspected.

  Usage (normally via UI_scan.bat):
    powershell -NoProfile -ExecutionPolicy Bypass -File utils\UI_scan.ps1 -Port COM6
    powershell ... -Port COM6 -Start 0 -End 6 -IntervalMs 2000
#>

[CmdletBinding()]
param(
    [ValidatePattern('^(COM[1-9][0-9]*)?$')]
    [string]$Port = "COM6",
    [ValidatePattern('^(0*[0-7])?$')]
    [string]$Start = "0",
    [ValidatePattern('^(0*[0-7])?$')]
    [string]$End = "6",
    [ValidateRange(1, 2147483647)]
    [int]$IntervalMs = 2000,
    [switch]$NoPause
)

$ErrorActionPreference = "Stop"
if (-not $Port) { $Port = "COM6" }
$first = if ($Start) { [int]$Start } else { 0 }
$last = if ($End) { [int]$End } else { 6 }
if ($first -gt $last) {
    Write-Error "Start must be less than or equal to End." -ErrorAction Continue
    exit 2
}
$script:sp = $null
$script:rx = ""
$script:lastDetail = ""

function Send-Line([string]$line) {
    $bytes = [Text.Encoding]::ASCII.GetBytes($line + "`n")
    $script:sp.Write($bytes, 0, $bytes.Length)
    $script:sp.BaseStream.Flush()
}

function Pump-Rx {
    if ($script:sp.BytesToRead -gt 0) {
        $script:rx += $script:sp.ReadExisting()
        # keep the latest detailed PSRAM log line (may arrive around the reply)
        $ms = [regex]::Matches($script:rx,
            'PSRAM used \d+%: (\d+)/(\d+) KB \(free (\d+) KB\)')
        if ($ms.Count -gt 0) {
            $m = $ms[$ms.Count - 1]
            $script:lastDetail = "{0}/{1} KB, free {2} KB" -f `
                $m.Groups[1].Value, $m.Groups[2].Value, $m.Groups[3].Value
        }
    }
}

function Wait-Token([string]$token, [int]$timeoutSec) {
    $deadline = [DateTime]::Now.AddSeconds($timeoutSec)
    while ($true) {
        Pump-Rx
        $idx = $script:rx.IndexOf($token)
        if ($idx -ge 0) {
            $script:rx = $script:rx.Substring($idx + $token.Length)
            return $true
        }
        if ([DateTime]::Now -ge $deadline) {
            return $false
        }
        Start-Sleep -Milliseconds 15
        if ($script:rx.Length -gt 262144) {
            $script:rx = $script:rx.Substring($script:rx.Length - 65536)
        }
    }
}

# Wait for "bk:ram,<pct>\n"; return @{Pct; Detail} (Pct=-1 on timeout).
# The device also logs "PSRAM used X%: U/T KB (free F KB)" before the reply;
# capture it to print the detailed KB figures.
function Wait-RamPct([int]$timeoutSec) {
    $deadline = [DateTime]::Now.AddSeconds($timeoutSec)
    while ([DateTime]::Now -lt $deadline) {
        Pump-Rx
        $idx = $script:rx.IndexOf("bk:ram,")
        if ($idx -ge 0) {
            $nl = $script:rx.IndexOf("`n", $idx)
            if ($nl -ge 0) {
                $line = $script:rx.Substring($idx, $nl - $idx)
                $script:rx = $script:rx.Substring($nl + 1)
                $pct = -1
                if ($line -match 'bk:ram,(\d+)') { $pct = [int]$Matches[1] }
                # give the log line a moment to arrive, then use the last detail
                Start-Sleep -Milliseconds 120
                Pump-Rx
                return @{ Pct = $pct; Detail = $script:lastDetail }
            }
        }
        Start-Sleep -Milliseconds 15
        if ($script:rx.Length -gt 262144) {
            $script:rx = $script:rx.Substring($script:rx.Length - 65536)
        }
    }
    return @{ Pct = -1; Detail = "" }
}

try {
    $serial = New-Object System.IO.Ports.SerialPort $Port, 115200, "None", 8, "One"
    $serial.ReadTimeout = 200
    $serial.WriteTimeout = 15000
    $serial.Open()
    # CH343 auto-reset circuit: keep DTR/RTS deasserted so the board keeps running
    $serial.DtrEnable = $false
    $serial.RtsEnable = $false
    Start-Sleep -Milliseconds 150
    $serial.DiscardInBuffer()
    $script:sp = $serial
} catch {
    Write-Host "[UI_scan] cannot open ${Port}: $($_.Exception.Message)" -ForegroundColor Red
    exit 2
}

$exitCode = 0
try {
    # ---- bind ----------------------------------------------------------
    $bound = $false
    for ($n = 0; $n -lt 20; $n++) {
        Send-Line "cn:esp"
        if (Wait-Token "bk:esp" 1) { $bound = $true; break }
    }
    if (-not $bound) {
        throw "no bk:esp reply on $Port (port busy or firmware not running?)"
    }
    Write-Host "[UI_scan] bound to $Port, scanning ui $first..$last every ${IntervalMs} ms"

    # ---- scan: load -> read RAM (peak) -> unload ----------------------
    for ($i = $first; $i -le $last; $i++) {
        Start-Sleep -Milliseconds $IntervalMs
        Send-Line ("su:{0}" -f $i)
        Start-Sleep -Milliseconds 150
        $script:lastDetail = ""
        Send-Line "cn:ram"
        $ram = Wait-RamPct 5
        if ($ram.Pct -lt 0) {
            Write-Host ("[UI_scan] ui[{0}]  no bk:ram reply" -f $i) -ForegroundColor Yellow
        } elseif ($ram.Detail -ne "") {
            Write-Host ("[UI_scan] ui[{0}]  PSRAM {1}%  ({2})  [peak before unload]" `
                -f $i, $ram.Pct, $ram.Detail) -ForegroundColor Cyan
        } else {
            Write-Host ("[UI_scan] ui[{0}]  PSRAM {1}%  [peak before unload]" `
                -f $i, $ram.Pct) -ForegroundColor Cyan
        }
        Send-Line ("ul:n,ui,{0}" -f $i)
        Start-Sleep -Milliseconds 100
    }
    Write-Host "[UI_scan] done. Last page left loaded for inspection." -ForegroundColor Green
    if (-not $NoPause) {
        [void](Read-Host "[UI_scan] press Enter to exit")
    }
} catch {
    Write-Host "[UI_scan] ERROR: $($_.Exception.Message)" -ForegroundColor Red
    $exitCode = 1
} finally {
    try { $serial.Close() } catch { }
}

exit $exitCode
