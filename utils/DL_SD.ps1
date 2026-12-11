<#
  DL_SD.ps1 - PlugPet resource sync over UART (TF card or internal Flash)
  ------------------------------------------------------------------
  Flow:
    cn:esp -> bk:esp   bind port
    cn:sdr -> bk:vsd,crc   pause playback and prepare storage
    fc:<rel> -> fc:<size>,<crc32hex> or fc:missing
    md:<rel>  -> md:ok create directory (source sdcard\ folder)
    fw:<rel>,<size>,<crc32hex>
              -> fw:go device opens a staging file; host then writes <size> raw bytes
              -> fw:ok device verified CRC and committed the file (fw:err = retry)
    cn:sdd -> bk:sdv or bk:sdconfigerr after reloading config.txt

  The device checks file size and CRC on its mounted storage before skipping
  unchanged files. -Full sends every file. Older firmware also gets every file.
  Existing device files that are absent from the source are left in place.

  Source defaults to <repo>\release\sdcard (fallback: <repo>\sdcard).
  Override with -Source <dir>.

  Usage (normally via DL_SD.bat):
    powershell -NoProfile -ExecutionPolicy Bypass -File utils\DL_SD.ps1 -Port COM6
#>

[CmdletBinding()]
param(
    [ValidatePattern('^(COM[1-9][0-9]*)?$')]
    [string]$Port = "COM6",
    [string]$Source = "",
    [int]$Baud = 115200,
    [int]$ChunkSize = 4096,
    [string]$Manifest = "", # Accepted for compatibility with older scripts
    [switch]$ProgressLines,
    [switch]$Full
)

$ErrorActionPreference = "Stop"
if (-not $Port) { $Port = "COM6" }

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
if ($Manifest) {
    Write-Verbose "Local manifests are no longer used."
}
if ($ChunkSize -lt 1 -or $Baud -lt 1) {
    throw "ChunkSize and Baud must be positive."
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

# Match whole reply lines. Firmware logs may repeat the same token.
function Wait-Reply([string]$pattern, [int]$timeoutSec) {
    $clock = [Diagnostics.Stopwatch]::StartNew()
    while ($clock.Elapsed.TotalSeconds -lt $timeoutSec) {
        $script:rx += $script:sp.ReadExisting()
        while (($idx = $script:rx.IndexOf("`n")) -ge 0) {
            $line = $script:rx.Substring(0, $idx).TrimEnd("`r")
            $script:rx = $script:rx.Substring($idx + 1)
            if ($line -cmatch $pattern) { return $line }
        }
        if ($script:rx.Length -gt 4096) { $script:rx = "" }
        Start-Sleep -Milliseconds 15
    }
    return $null
}

function Get-RelPath([string]$full, [string]$base) {
    return $full.Substring($base.Length).TrimStart('\', '/').Replace('\', '/')
}

$dirs = @(Get-ChildItem -LiteralPath $root -Recurse -Directory)
$files = @(Get-ChildItem -LiteralPath $root -Recurse -File)
foreach ($entry in ($dirs + $files)) {
    $rel = Get-RelPath $entry.FullName $root
    if ($rel -cmatch '[^ -~]|[:,]' -or $rel.Length -ge 152 -or
        $rel -match '[. ](/|$)|\.\.|^ppsync\.(new|bak|txn)(/|$)') {
        throw "Unsupported device resource path: $rel"
    }
}

Write-Host ("[DL_SD] source: {0}" -f $root)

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
    $bound = $false
    for ($i = 0; $i -lt 20; $i++) {
        Send-Line "cn:esp"
        if (Wait-Reply '^bk:esp$' 1) { $bound = $true; break }
    }
    if (-not $bound) {
        throw "no bk:esp reply on $Port (port busy or firmware not running?)"
    }
    Write-Host "[DL_SD] bound to $Port"

    Send-Line "cn:sdr"
    $ready = Wait-Reply '^bk:(vsd(?:,crc)?|err)$' 40
    if (-not $ready -or $ready -eq "bk:err") {
        throw "device could not prepare resource storage"
    }
    $supportsCrc = $ready -eq "bk:vsd,crc"
    if (-not $supportsCrc) {
        Write-Host "[DL_SD] older firmware: sending all files; config reload status may be unavailable." -ForegroundColor Yellow
    }

    foreach ($d in $dirs) {
        $rel = Get-RelPath $d.FullName $root
        Send-Line "md:$rel"
        if ((Wait-Reply '^md:(ok|err)$' 5) -ne "md:ok") {
            throw "mkdir failed on device: $rel"
        }
    }

    $sw = [Diagnostics.Stopwatch]::StartNew()
    $sent = 0
    $sentBytes = 0
    $unchanged = 0
    function Write-SyncProgress {
        if ($ProgressLines) {
            $speed = [int]($sentBytes / 1024 / [Math]::Max($sw.Elapsed.TotalSeconds, 0.001))
            Write-Host "PP_PROGRESS $sent $unchanged $($files.Count) $speed"
        }
    }
    foreach ($file in $files) {
        $rel = Get-RelPath $file.FullName $root
        $bytes = [IO.File]::ReadAllBytes($file.FullName)
        $crc = [Crc32]::Compute($bytes).ToString("x8")
        if ($supportsCrc -and -not $Full) {
            Send-Line "fc:$rel"
            $checksum = Wait-Reply '^fc:(missing|err|[0-9]+,[0-9a-f]{8})$' 20
            if (-not $checksum -or $checksum -eq "fc:err") {
                throw "could not read device checksum: $rel"
            }
            if ($checksum -eq ("fc:{0},{1}" -f $bytes.Length, $crc)) {
                $unchanged++
                Write-SyncProgress
                continue
            }
        }

        Send-Line ("fw:{0},{1},{2}" -f $rel, $bytes.Length, $crc)
        if ((Wait-Reply '^fw:(go|err)$' 10) -ne "fw:go") {
            throw "device refused file: $rel"
        }
        $off = 0
        while ($off -lt $bytes.Length) {
            $n = [Math]::Min($ChunkSize, $bytes.Length - $off)
            $serial.Write($bytes, $off, $n)
            $off += $n
        }
        $serial.BaseStream.Flush()
        if ((Wait-Reply '^fw:(ok|err)$' 60) -ne "fw:ok") {
            throw "device could not commit file: $rel"
        }
        $sent++
        $sentBytes += $bytes.Length
        Write-SyncProgress
        Write-Host ("[{0,3}/{1}] {2}  ({3:N0} B)" -f ($sent + $unchanged), $files.Count, $rel, $bytes.Length)
    }

    Send-Line "cn:sdd"
    $result = Wait-Reply '^bk:(sdv|sdconfigerr|err)$' 60
    if ($result -eq "bk:sdconfigerr") {
        throw "files transferred, but the device could not load config.txt"
    }
    if ($result -ne "bk:sdv") {
        throw "device did not confirm configuration reload"
    }
    $secs = [Math]::Max($sw.Elapsed.TotalSeconds, 0.001)
    $msg = "[DL_SD] done: {0} file(s), {1:N0} B in {2:N1}s, device verified unchanged={3}" -f `
        $sent, $sentBytes, $secs, $unchanged
    Write-Host $msg -ForegroundColor Green
} catch {
    Write-Host "[DL_SD] ERROR: $($_.Exception.Message)" -ForegroundColor Red
    $exitCode = 1
} finally {
    $serial.Dispose()
}
exit $exitCode
