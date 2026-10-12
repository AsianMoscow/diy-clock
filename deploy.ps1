# Публикация изменений одной командой (из корня репозитория):
#   .\deploy.ps1             — git push и обновление сервера на роутере
#   .\deploy.ps1 -Firmware   — то же + прошивка часов по воздуху
# Роутер обновляется из той ветки, на которой он стоит (обычно dev).
# Для входа на роутер без пароля нужен SSH-ключ — см. README, раздел «Обновление».
param(
    [switch]$Firmware,
    [string]$Router = "root@192.168.10.10"
)

$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot

function Step($text) { Write-Host ">> $text" -ForegroundColor Cyan }
function Fail($text) { Write-Host "!! $text" -ForegroundColor Red; exit 1 }

$branch = (git rev-parse --abbrev-ref HEAD).Trim()
Step "Ветка: $branch"

$dirty = git status --porcelain
if ($dirty) {
    Write-Host "Есть незакоммиченные изменения — они НЕ уйдут:" -ForegroundColor Yellow
    $dirty | ForEach-Object { Write-Host "   $_" }
    $answer = Read-Host "Продолжить без них? (y/n)"
    if ($answer -ne "y") { exit 0 }
}

Step "git push"
git push
if ($LASTEXITCODE -ne 0) { Fail "git push не удался" }

Step "Обновляю сервер на роутере"
ssh $Router clock-update
if ($LASTEXITCODE -ne 0) { Fail "обновление на роутере не удалось" }

if ($Firmware) {
    Step "Прошиваю часы по воздуху"
    $pio = Get-Command pio -ErrorAction SilentlyContinue
    $pioPath = if ($pio) { $pio.Source } else { Join-Path $env:USERPROFILE ".platformio\penv\Scripts\pio.exe" }
    Push-Location firmware
    try {
        & $pioPath run -e ota -t upload
        if ($LASTEXITCODE -ne 0) { Fail "прошивка не удалась" }
    } finally { Pop-Location }
}

Step "Готово"
