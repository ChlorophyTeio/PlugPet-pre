<#
  DL_SD.ps1 - PlugPet resource sync over UART (TF card or internal Flash)
  ------------------------------------------------------------------
  Flow:
    cn:esp -> bk:esp   bind port
    cn:sdr -> bk:vsd   device stops playback, releases caches, KEEPS existing files
    md:<rel>  -> md:ok create directory (source sdcard\ folder)
    fw:<rel>,<size>,<crc32hex>
              -> fw:go device opens the file; host then writes <size> raw bytes
              -> fw:ok device verified CRC and closed the file (fw:err = retry)
    cn:sdd -> bk:sdv   device exits update mode and reloads config.txt

  Only files whose content (size + CRC32) differs from the local manifest
  (utils\.dl_sd_manifest.txt, written after each successful upload) are sent.
  Files not sent are left untouched.
  Use -Full for the first sync after changing devices or storage.
  (Files deleted locally are NOT removed from the device.)

  Source defaults to <repo>\release\sdcard (fallback: <repo>\sdcard).
  Override with -Source <dir>.

  Usage (normally via DL_SD.bat):
    powershell -NoProfile -ExecutionPolicy Bypass -File utils\DL_SD.ps1 -Port COM6
#>

param(
    [string]$Port = "COM6",
    [string]$Source = "",
    [int]$Baud = 115200,
    [int]$ChunkSize = 4096,
    [string]$Manifest = "",
    [switch]$Full
)

$ErrorActionPreference = "Stop"

if (-not $Source) {
    # SD content lives in release\sdcard; keep the old repo-root sdcard as fallback.
    $repoRoot = Split-Path -Parent $PSScriptRoot
    foreach ($candidate in @(
        (Join-Path $repoRoot "release\sdcard"),
        (Join-Path $repoRoot "sdcard")
    )) {
        if (Test-Path -LiteralPath $candidate -PathType Container) {
            $Source = $candidate
            break
        }
    }
    if (-not $Source) {
        $Source = Join-Path $repoRoot "release\sdcard"
    }
}
if (-not (Test-Path -LiteralPath $Source -PathType Container)) {
    Write-Host "[DL_SD] source folder not found: $Source" -ForegroundColor Red
    exit 2
}
$root = (Resolve-Path -LiteralPath $Source).Path.TrimEnd('\', '/')
if (-not $Manifest) {
    $Manifest = Join-Path $PSScriptRoot ".dl_sd_manifest.txt"
}

$script:sp = $null
$script:rx = ""

# CRC32 (same polynomial/algorithm as the device's img_crc32)
if (-not ('Crc32' -as [type])) {
    Add-Type -TypeDefinition @"
public static class Crc32 {
    private static readonly uint[] T = new uint[256];
    static Crc32() {
        for (uint i = 0; i < 256; i++) {
            uint c = i;
            for (int k = 0; k < 8; k++) {
                c = ((c & 1) != 0) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            }
            T[i] = c;
        }
    }
    public static uint Compute(byte[] data) {
        uint crc = 0xFFFFFFFFu;
        for (int i = 0; i < data.Length; i++) {
            crc = (crc >> 8) ^ T[(crc ^ data[i]) & 0xFF];
        }
        return ~crc;
    }
}
"@
}

function Send-Line([string]$line) {
    $bytes = [Text.Encoding]::ASCII.GetBytes($line + "`n")
    $script:sp.Write($bytes, 0, $bytes.Length)
    $script:sp.BaseStream.Flush()
}

# Search the RX stream for $token (ESP logs are interleaved with replies).
function Wait-Token([string]$token, [int]$timeoutSec) {
    $deadline = [DateTime]::Now.AddSeconds($timeoutSec)
    while ($true) {
        $idx = $script:rx.IndexOf($token)
        if ($idx -ge 0) {
            $script:rx = $script:rx.Substring($idx + $token.Length)
            return $true
        }
        if ([DateTime]::Now -ge $deadline) {
            return $false
        }
        if ($script:sp.BytesToRead -gt 0) {
            $script:rx += $script:sp.ReadExisting()
        } else {
            Start-Sleep -Milliseconds 15
        }
        if ($script:rx.Length -gt 262144) {
            $script:rx = $script:rx.Substring($script:rx.Length - 65536)
        }
    }
}

function Get-RelPath([string]$full, [string]$base) {
    return $full.Substring($base.Length).TrimStart('\', '/').Replace('\', '/')
}

# Manifest: line = "<crc32hex> <size> <relative/path>"
function Read-Manifest([string]$path) {
    $map = @{}
    if (-not (Test-Path -LiteralPath $path)) {
        return $map
    }
    foreach ($line in (Get-Content -LiteralPath $path -Encoding ASCII)) {
        if ($line.Trim() -eq "" -or $line.StartsWith("#")) { continue }
        $parts = $line -split ' ', 3
        if ($parts.Count -eq 3) {
            $map[$parts[2]] = @{ Crc = $parts[0].ToLower(); Size = [long]$parts[1] }
        }
    }
    return $map
}

function Write-Manifest($map, [string]$path) {
    $lines = New-Object System.Collections.Generic.List[string]
    $lines.Add("# ESP_desk DL_SD manifest v1: <crc32hex> <size> <relative/path>")
    foreach ($k in ($map.Keys | Sort-Object)) {
        $lines.Add(("{0} {1} {2}" -f $map[$k].Crc, $map[$k].Size, $k))
    }
    [IO.File]::WriteAllLines($path, $lines, (New-Object Text.ASCIIEncoding))
}

# ---- 1. scan local files and decide what to send ------------------------
$manifestMap = @{}
if (-not $Full) {
    $manifestMap = Read-Manifest $Manifest
}

$dirs = @(Get-ChildItem -LiteralPath $root -Recurse -Directory)
$files = @(Get-ChildItem -LiteralPath $root -Recurse -File)
$localSet = @{}
$toSend = New-Object System.Collections.Generic.List[object]
$unchanged = 0

foreach ($f in $files) {
    $rel = Get-RelPath $f.FullName $root
    $localSet[$rel] = $true
    $bytes = [IO.File]::ReadAllBytes($f.FullName)
    $crc = [Crc32]::Compute($bytes).ToString("x8")
    $entry = $manifestMap[$rel]
    if ($entry -and $entry.Crc -eq $crc -and
        $entry.Size -eq [long]$bytes.Length) {
        $unchanged++
        continue
    }
    $toSend.Add([pscustomobject]@{
        Rel = $rel; Bytes = $bytes; Crc = $crc; Size = [long]$bytes.Length
    })
}
$removed = @($manifestMap.Keys | Where-Object { -not $localSet.ContainsKey($_) })

$sendBytes = 0
foreach ($item in $toSend) { $sendBytes += $item.Size }

Write-Host ("[DL_SD] source: {0}" -f $root)
Write-Host ("[DL_SD] changed={0} unchanged={1} removed-locally={2}, {3:N0} B to send" -f `
    $toSend.Count, $unchanged, $removed.Count, $sendBytes) -ForegroundColor Cyan
if ($removed.Count -gt 0) {
    Write-Host "[DL_SD] note: files removed locally stay on the device (no delete command)." -ForegroundColor Yellow
}

if ($toSend.Count -eq 0) {
    Write-Host "[DL_SD] already up to date, nothing to send." -ForegroundColor Green
    exit 0
}

try {
    $serial = New-Object System.IO.Ports.SerialPort $Port, $Baud, "None", 8, "One"
    $serial.ReadTimeout = 200
    $serial.WriteTimeout = 15000
    $serial.Open()
    # Keep DTR/RTS deasserted so the board keeps running.
    $serial.DtrEnable = $false
    $serial.RtsEnable = $false
    Start-Sleep -Milliseconds 150
    $serial.DiscardInBuffer()
    $script:sp = $serial
} catch {
    Write-Host "[DL_SD] cannot open ${Port}: $($_.Exception.Message)" -ForegroundColor Red
    exit 2
}

$exitCode = 0
try {
    # ---- 2. bind -------------------------------------------------------
    $bound = $false
    for ($i = 0; $i -lt 20; $i++) {
        Send-Line "cn:esp"
        if (Wait-Token "bk:esp" 1) { $bound = $true; break }
    }
    if (-not $bound) {
        throw "no bk:esp reply on $Port (port busy or firmware not running?)"
    }
    Write-Host "[DL_SD] bound to $Port"

    # ---- 3. prepare ----------------------------------------------------
    Send-Line "cn:sdr"
    if (-not (Wait-Token "bk:vsd" 40)) {
        throw "device did not reply bk:vsd (check the resource storage mount)"
    }
    Write-Host ("[DL_SD] device ready (bk:vsd, selective), sending {0} file(s)..." -f `
        $toSend.Count)

    foreach ($d in $dirs) {
        $rel = Get-RelPath $d.FullName $root
        Send-Line "md:$rel"
        if (-not (Wait-Token "md:ok" 5)) {
            throw "mkdir failed on device: $rel"
        }
    }

    # ---- 4. transfer changed files -------------------------------------
    $sw = [Diagnostics.Stopwatch]::StartNew()
    $done = 0
    $sentBytes = 0
    foreach ($item in $toSend) {
        $done++
        $bytes = $item.Bytes
        Send-Line ("fw:{0},{1},{2}" -f $item.Rel, $item.Size, $item.Crc)
        if (-not (Wait-Token "fw:go" 10)) {
            throw "device refused file: $($item.Rel)"
        }

        $off = 0
        while ($off -lt $bytes.Length) {
            $n = [Math]::Min($ChunkSize, $bytes.Length - $off)
            $serial.Write($bytes, $off, $n)
            $off += $n
        }
        $serial.BaseStream.Flush()

        if (-not (Wait-Token "fw:ok" 60)) {
            throw "no fw:ok for $($item.Rel) (transfer aborted on device; CRC or timeout)"
        }
        # Only record files the device confirmed (CRC verified)
        $manifestMap[$item.Rel] = @{ Crc = $item.Crc; Size = $item.Size }
        $sentBytes += $item.Size
        $pct = if ($sendBytes -gt 0) { 100.0 * $sentBytes / $sendBytes } else { 100 }
        Write-Host ("[{0,3}/{1}] {2}  ({3:N0} B)  {4,5:N1}%" -f `
            $done, $toSend.Count, $item.Rel, $item.Size, $pct)
    }

    # ---- 5. finish (device reloads config) -----------------------------
    Send-Line "cn:sdd"
    if (-not (Wait-Token "bk:sdv" 60)) {
        throw "device did not reply bk:sdv (config reload failed?)"
    }
    $sw.Stop()
    $secs = [Math]::Max($sw.Elapsed.TotalSeconds, 0.001)
    $msg = "[DL_SD] done: {0} file(s), {1:N0} B in {2:N1}s ({3:N1} KB/s), unchanged={4}" -f `
        $toSend.Count, $sentBytes, $secs, ($sentBytes / 1024 / $secs), $unchanged
    Write-Host $msg -ForegroundColor Green
} catch {
    Write-Host "[DL_SD] ERROR: $($_.Exception.Message)" -ForegroundColor Red
    Write-Host ("[DL_SD] resource sync may be incomplete. Re-run (selective will resume); " +
                "if the port is stuck, press RESET.") -ForegroundColor Yellow
    $exitCode = 1
} finally {
    try { $serial.Close() } catch { }
    # Persist progress for confirmed files (also after errors)
    try { Write-Manifest $manifestMap $Manifest } catch { }
}

exit $exitCode
