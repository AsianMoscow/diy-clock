# Сменить IP роутера (и часов) во всех файлах проекта на ПК — после переезда на другой роутер.
#   .\set-ip.ps1 -RouterIp 192.168.1.10                 — IP часов станет 192.168.1.64
#   .\set-ip.ps1 -RouterIp 192.168.1.10 -ClockIp 192.168.1.50
# Меняет:
#   firmware\include\secrets.h   SERVER_HOST  (файл не в git — если его нет, создаст из примера)
#   firmware\platformio.ini      upload_port  (OTA)
#   deploy.ps1                   адрес роутера по умолчанию
# После этого часы надо перешить: cd firmware; pio run -e ota -t upload  (или -e usb)
param(
    [Parameter(Mandatory = $true)][string]$RouterIp,
    [string]$ClockIp
)

$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot

$ipRe = '^\d{1,3}\.\d{1,3}\.\d{1,3}\.\d{1,3}$'
if ($RouterIp -notmatch $ipRe) { Write-Host "!! Неверный IP: $RouterIp" -ForegroundColor Red; exit 1 }
if (-not $ClockIp) { $ClockIp = ($RouterIp -replace '\.\d+$', '') + '.64' }
if ($ClockIp -notmatch $ipRe) { Write-Host "!! Неверный IP часов: $ClockIp" -ForegroundColor Red; exit 1 }

# Правка с сохранением кодировки (BOM есть/нет) и концов строк
function Edit-File($path, $pattern, $replacement) {
    $full = Join-Path $PSScriptRoot $path
    $bytes = [IO.File]::ReadAllBytes($full)
    $bom = $bytes.Length -ge 3 -and $bytes[0] -eq 0xEF -and $bytes[1] -eq 0xBB -and $bytes[2] -eq 0xBF
    $enc = New-Object Text.UTF8Encoding($bom)
    $text = [IO.File]::ReadAllText($full, $enc)
    $new = [regex]::Replace($text, $pattern, $replacement)
    if ($new -ne $text) {
        [IO.File]::WriteAllText($full, $new, $enc)
        Write-Host ">> $path" -ForegroundColor Cyan
    } else {
        Write-Host "   $path — без изменений"
    }
}

$secrets = "firmware\include\secrets.h"
if (-not (Test-Path $secrets)) {
    Copy-Item "firmware\include\secrets.example.h" $secrets
    Write-Host "!! secrets.h не было — создан из примера, впишите WIFI_SSID и WIFI_PASS" -ForegroundColor Yellow
}

Edit-File $secrets '(#define\s+SERVER_HOST\s+")[^"]*(")' "`${1}$RouterIp`${2}"
Edit-File "firmware\platformio.ini" '(?m)^(upload_port\s*=\s*)\d{1,3}(\.\d{1,3}){3}' "`${1}$ClockIp"
Edit-File "deploy.ps1" '(\[string\]\$Router\s*=\s*"root@)[^"]*(")' "`${1}$RouterIp`${2}"

Write-Host ""
Write-Host "Роутер: $RouterIp   Часы (OTA): $ClockIp" -ForegroundColor Green
Write-Host "Дальше: cd firmware; pio run -e ota -t upload   (не видно по воздуху — -e usb)"
Write-Host "SSH-ключ на новый роутер:"
Write-Host "  type `$env:USERPROFILE\.ssh\id_ed25519.pub | ssh root@$RouterIp `"cat >> /etc/dropbear/authorized_keys`""
