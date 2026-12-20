# Релиз одной командой по версии из firmware/VERSION.
# SPDX-License-Identifier: GPL-3.0-only
# Copyright (C) 2026 AsianMoscow
# Запуск из корня репозитория, на ветке dev, когда всё закоммичено и проверено:
#   .\deploy\windows\release.ps1              — выпустить текущую версию из firmware/VERSION
#   .\deploy\windows\release.ps1 -DryRun      — только показать версию и что войдёт в релиз
#
# Версия уже лежит в firmware/VERSION и поднимается каждым коммитом (шаг выбирает агент:
# patch / minor / major). Скрипт номер не считает и не меняет.
# Что делает: проверяет, что тега vX.Y.Z ещё нет, сливает dev в main («Релиз X.Y.Z»),
# ставит тег vX.Y.Z, всё пушит и возвращается в dev.
param(
    [switch]$DryRun
)

$ErrorActionPreference = "Stop"
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8   # кириллица из git
Set-Location -LiteralPath (Join-Path $PSScriptRoot '..\..')

function Step($text) { Write-Host ">> $text" -ForegroundColor Cyan }
function Fail($text) { Write-Host "!! $text" -ForegroundColor Red; exit 1 }
function Run {               # git с проверкой: при ошибке — стоп
    & git @args
    if ($LASTEXITCODE -ne 0) { Fail "не удалось: git $($args -join ' ')" }
}

$branch = (git rev-parse --abbrev-ref HEAD).Trim()
if ($branch -ne "dev") { Fail "Релиз выпускается из ветки dev, а сейчас $branch (git switch dev)" }
if (git status --porcelain --untracked-files=no) {
    git status --short --untracked-files=no
    Fail "Есть незакоммиченные изменения — сначала git add / git commit"
}

Step "Забираю свежие ветки и теги"
Run fetch -q --tags origin
Run pull -q --ff-only

# Версия для релиза — ровно то, что записано в firmware/VERSION
$next = (Get-Content firmware/VERSION -Raw).Trim()
if ($next -notmatch '^\d+\.\d+\.\d+$') { Fail "firmware/VERSION должен быть в формате X.Y.Z, а там: '$next'" }
$tag = "v$next"
if (git tag -l $tag) { Fail "Тег $tag уже есть — поднимите версию в firmware/VERSION новым коммитом" }

$changes = @(git log "origin/main..HEAD" --no-merges --format="%s")
if ($changes.Count -eq 0) { Fail "В dev нет ничего нового по сравнению с main — выпускать нечего" }

Write-Host ""
Write-Host "Версия из firmware/VERSION: $next   (тег $tag)" -ForegroundColor Yellow
Write-Host "Что войдёт:"
$changes | ForEach-Object { Write-Host "   • $_" }
Write-Host ""
if ($DryRun) { Write-Host "Это пробный запуск (-DryRun) — ничего не изменено."; exit 0 }

$answer = Read-Host "Выпустить ${tag}? (y/n)"
if ($answer -ne "y") { exit 0 }

Step "Релиз в main"
Run switch -q main
Run pull -q --ff-only
& git merge --no-ff dev -m "Релиз $next"
if ($LASTEXITCODE -ne 0) {
    Fail "Конфликт при слиянии dev в main. Разрешите его (git status), закоммитьте, затем: git tag $tag; git push; git push origin $tag; git switch dev"
}
Run tag $tag
Run push -q
Run push -q origin $tag

Run switch -q dev
Step "Готово: $tag. Прошивка — .\deploy\windows\deploy.ps1 -Firmware"
