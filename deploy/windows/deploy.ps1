# Публикация изменений одной командой (из корня репозитория):
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 AsianMoscow
#   .\deploy\windows\deploy.ps1             — git push в текущую ветку
#   .\deploy\windows\deploy.ps1 -Firmware   — то же + прошивка часов по воздуху
# Сервер на VPS обновляется вручную (см. ai-agents/VPS.md); push в dev запускает OTA-сборку.
param(
    [switch]$Firmware
)

$ErrorActionPreference = "Stop"
Set-Location -LiteralPath (Join-Path $PSScriptRoot '..\..')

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
