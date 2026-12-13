@echo off
setlocal EnableExtensions DisableDelayedExpansion
rem Edit this port (1-65535), then restart the launcher.
set "WEBUI_PORT=8765"

title PlugPet WebUI
set "WEBUI_FILE=%~dp0PC_Assistant.html"
if /i "%~1"=="--no-browser" set "WEBUI_NO_BROWSER=1"
powershell.exe -NoLogo -NoProfile -NonInteractive -Command ^
  "$ErrorActionPreference='Stop';" ^
  "$port=0; if (![int]::TryParse($env:WEBUI_PORT,[ref]$port) -or $port -lt 1 -or $port -gt 65535) {throw 'Invalid WEBUI_PORT. Use 1-65535.'};" ^
  "$page=[IO.File]::ReadAllBytes($env:WEBUI_FILE);" ^
  "$url='http://127.0.0.1:'+$port+'/';" ^
  "$server=New-Object System.Net.HttpListener; $server.Prefixes.Add($url);" ^
  "try {" ^
  "  try {$server.Start()} catch {throw ('Cannot listen at '+$url+' Edit WEBUI_PORT or close the other server. '+$_.Exception.Message)};" ^
  "  Write-Host ('PlugPet WebUI: '+$url); Write-Host 'Close this window to stop the server.';" ^
  "  if (!$env:WEBUI_NO_BROWSER) {try {Start-Process $url} catch {Write-Warning 'Open the URL above in Chrome or Edge.'}};" ^
  "  while ($server.IsListening) {" ^
  "    $ctx=$server.GetContext(); $req=$ctx.Request; $res=$ctx.Response;" ^
  "    try {" ^
  "      if ($req.Url.AbsolutePath -notin '/','/index.html') {$res.StatusCode=404}" ^
  "      elseif ($req.HttpMethod -notin 'GET','HEAD') {$res.StatusCode=405}" ^
  "      else {" ^
  "        $res.ContentType='text/html; charset=utf-8'; $res.Headers['Cache-Control']='no-store';" ^
  "        $res.ContentLength64=$page.Length;" ^
  "        if ($req.HttpMethod -eq 'GET') {$res.OutputStream.Write($page,0,$page.Length)}" ^
  "      }" ^
  "    } catch [System.Net.HttpListenerException] { } finally {$res.Close()}" ^
  "  }" ^
  "} finally {$server.Close()}"
if errorlevel 1 (
    if not defined WEBUI_NO_BROWSER pause
    exit /b 1
)
