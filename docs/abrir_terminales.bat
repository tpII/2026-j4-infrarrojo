<# :
@echo off
chcp 65001 >nul
title IREthernet J4 - Servidor Local y Detector USB de Nodos
set "IRETH_DOCS_DIR=%~dp0"
set "IRETH_BAT_FILE=%~f0"
powershell -NoProfile -ExecutionPolicy Bypass -Command "Invoke-Expression ([System.IO.File]::ReadAllText($env:IRETH_BAT_FILE, [System.Text.Encoding]::UTF8))"
pause
exit /b
#>

$ErrorActionPreference = "Stop"
$docsDir = $env:IRETH_DOCS_DIR.TrimEnd('\', '/')

Write-Host "============================================================" -ForegroundColor Cyan
Write-Host "  IREthernet J4 - Terminales de Nodo (PowerShell Nativo)" -ForegroundColor Cyan
Write-Host "  Sin Python ni Arduino IDE - Con Deteccion Automatica USB" -ForegroundColor Cyan
Write-Host "============================================================" -ForegroundColor Cyan
Write-Host ""

# 1. Levantar servidor HTTP nativo en localhost (puerto libre entre 8000 y 8010)
$listener = $null
$port = 8000
for ($p = 8000; $p -le 8010; $p++) {
    try {
        $l = New-Object System.Net.HttpListener
        $l.Prefixes.Add("http://localhost:$p/")
        $l.Start()
        $listener = $l
        $port = $p
        break
    } catch {
        if ($l) { try { $l.Close() } catch {} }
    }
}

if (-not $listener) {
    Write-Host "[ERROR] No se pudo abrir un puerto HTTP local entre 8000 y 8010." -ForegroundColor Red
    exit 1
}

$baseUrl = "http://localhost:$port"
Write-Host "[HTTP] Servidor local activo en $baseUrl/" -ForegroundColor Green
Write-Host "[HTTP] Carpeta servida: $docsDir" -ForegroundColor DarkGray
Write-Host "[INFO] Deja esta ventana abierta mientras uses las terminales (Ctrl+C para cerrar)." -ForegroundColor Yellow
Write-Host ""

# 2. Helper: abrir pestana prefiriendo Chrome o Edge (requerido por Web Serial API)
function Open-BrowserTab([string]$url) {
    $candidates = @(
        "$env:ProgramFiles\Google\Chrome\Application\chrome.exe",
        "${env:ProgramFiles(x86)}\Google\Chrome\Application\chrome.exe",
        "$env:LOCALAPPDATA\Google\Chrome\Application\chrome.exe",
        "$env:ProgramFiles\Microsoft\Edge\Application\msedge.exe",
        "${env:ProgramFiles(x86)}\Microsoft\Edge\Application\msedge.exe"
    )
    foreach ($exe in $candidates) {
        if ($exe -and (Test-Path $exe)) {
            Start-Process -FilePath $exe -ArgumentList $url
            return
        }
    }
    Start-Process $url
}

# 3. Helper: detectar puertos COM de Arduino (2341/2A03) y ESP32/clones (1A86/10C4/0403)
function Get-BoardPorts {
    $found = @{}
    try {
        $devices = Get-CimInstance -ClassName Win32_PnPEntity -Filter "Name LIKE '%(COM%)'" -ErrorAction SilentlyContinue
        foreach ($d in $devices) {
            $id = [string]$d.PNPDeviceID
            if ($id -match 'VID_(2341|2A03|1A86|10C4|0403)') {
                if ($d.Name -match '\((COM\d+)\)') {
                    $com = $Matches[1]
                    $found[$com] = $d.Name
                }
            }
        }
    } catch {}
    return $found
}

# 4. Escaneo inicial de placas ya enchufadas
$knownPorts = Get-BoardPorts
if ($knownPorts.Count -gt 0) {
    Write-Host "[USB] Se detectaron $($knownPorts.Count) placa(s) conectada(s):" -ForegroundColor Green
    foreach ($com in ($knownPorts.Keys | Sort-Object)) {
        Write-Host "      -> $com : $($knownPorts[$com])" -ForegroundColor White
        Open-BrowserTab "$baseUrl/terminal_nodo.html?com=$com"
        Start-Sleep -Milliseconds 400
    }
} else {
    Write-Host "[USB] Ningun Arduino/ESP32 enchufado todavia." -ForegroundColor Yellow
    Write-Host "      Apenas enchufes una placa por USB, se abrira su terminal automaticamente." -ForegroundColor Yellow
    Open-BrowserTab "$baseUrl/terminal_nodo.html"
}
Write-Host ""
Write-Host "[USB] Vigilando conexiones/desconexiones USB en tiempo real..." -ForegroundColor Cyan

# 5. Bucle principal: atiende HTTP y vigila nuevos puertos USB simultaneamente
$mimeMap = @{
    ".html" = "text/html; charset=utf-8"
    ".htm"  = "text/html; charset=utf-8"
    ".js"   = "application/javascript; charset=utf-8"
    ".css"  = "text/css; charset=utf-8"
    ".json" = "application/json; charset=utf-8"
    ".svg"  = "image/svg+xml"
    ".png"  = "image/png"
    ".ico"  = "image/x-icon"
}

$ctxTask = $listener.GetContextAsync()
$lastScan = [DateTime]::UtcNow

try {
    while ($listener.IsListening) {
        if ($ctxTask.Wait(200)) {
            $ctx = $ctxTask.Result
            $ctxTask = $listener.GetContextAsync()
            try {
                $relPath = [Uri]::UnescapeDataString($ctx.Request.Url.AbsolutePath.TrimStart('/'))
                if ([string]::IsNullOrWhiteSpace($relPath)) { $relPath = "terminal_nodo.html" }
                $relPath = $relPath.Replace('/', '\')
                if ($relPath.Contains('..')) {
                    $ctx.Response.StatusCode = 403
                    $ctx.Response.Close()
                    continue
                }
                $fullPath = Join-Path $docsDir $relPath
                if (Test-Path -Path $fullPath -PathType Leaf) {
                    $bytes = [System.IO.File]::ReadAllBytes($fullPath)
                    $ext = [System.IO.Path]::GetExtension($fullPath).ToLowerInvariant()
                    $ctx.Response.ContentType = if ($mimeMap.ContainsKey($ext)) { $mimeMap[$ext] } else { "application/octet-stream" }
                    $ctx.Response.Headers.Add("Cache-Control", "no-store")
                    $ctx.Response.ContentLength64 = $bytes.Length
                    $ctx.Response.OutputStream.Write($bytes, 0, $bytes.Length)
                } else {
                    $ctx.Response.StatusCode = 404
                    $msg = [System.Text.Encoding]::UTF8.GetBytes("Archivo no encontrado: $relPath")
                    $ctx.Response.OutputStream.Write($msg, 0, $msg.Length)
                }
            } catch {
                try { $ctx.Response.StatusCode = 500 } catch {}
            } finally {
                try { $ctx.Response.Close() } catch {}
            }
        }

        if (([DateTime]::UtcNow - $lastScan).TotalMilliseconds -ge 1200) {
            $lastScan = [DateTime]::UtcNow
            $current = Get-BoardPorts

            foreach ($com in ($current.Keys | Sort-Object)) {
                if (-not $knownPorts.ContainsKey($com)) {
                    $knownPorts[$com] = $current[$com]
                    $ts = Get-Date -Format "HH:mm:ss"
                    Write-Host "[$ts] [USB] Placa conectada en $com ($($current[$com])) -> abriendo terminal!" -ForegroundColor Green
                    Open-BrowserTab "$baseUrl/terminal_nodo.html?com=$com"
                }
            }

            $removed = @()
            foreach ($com in $knownPorts.Keys) {
                if (-not $current.ContainsKey($com)) { $removed += $com }
            }
            foreach ($com in $removed) {
                $knownPorts.Remove($com)
                $ts = Get-Date -Format "HH:mm:ss"
                Write-Host "[$ts] [USB] Placa desconectada ($com)" -ForegroundColor DarkYellow
            }
        }
    }
} finally {
    if ($listener) {
        try { $listener.Stop() } catch {}
        try { $listener.Close() } catch {}
    }
}
