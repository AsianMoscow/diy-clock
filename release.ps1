# Релиз одной командой: номер версии считается сам.
# Запуск из корня репозитория, на ветке dev, когда всё закоммичено и проверено:
#   .\release.ps1              — номер выбирается по коммитам (см. ниже)
#   .\release.ps1 minor        — задать вручную: patch | minor | major
#   .\release.ps1 -DryRun      — только показать, какой будет номер и что войдёт
#
# Как выбирается номер (смотрим коммиты dev, которых ещё нет в main):
#   major — есть коммит, начинающийся с «!» , «Несовместимо» или «BREAKING»;
#   minor — есть «Фича…» / «feat…» или слита ветка feature/…;
#   patch — всё остальное (исправления, README, скрипты).
# Что делает: поднимает firmware/VERSION, коммитит «Версия X» в dev, сливает dev в main
# («Релиз X»), ставит тег vX, всё пушит и возвращается в dev.
param(
    [ValidateSet("auto", "patch", "minor", "major")]
    [string]$Bump = "auto",
    [switch]$DryRun
)

$ErrorActionPreference = "Stop"
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8   # кириллица из git
Set-Location $PSScriptRoot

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

# Последний релиз — старший тег vX.Y.Z
$tags = @(git tag -l "v*" | Where-Object { $_ -match '^v\d+\.\d+\.\d+$' } |
          Sort-Object { [version]$_.Substring(1) })
$last = if ($tags.Count) { $tags[-1] } else { "v0.0.0" }
$v = [version]$last.Substring(1)

# Что войдёт в релиз
$all = @(git log "origin/main..HEAD" --format="%s")
$changes = @(git log "origin/main..HEAD" --no-merges --format="%s")
if ($all.Count -eq 0) { Fail "В dev нет ничего нового по сравнению с main — выпускать нечего" }

$why = "вручную"
if ($Bump -eq "auto") {
    if ($all | Where-Object { $_ -match '^(!|Несовместимо|BREAKING)' }) {
        $Bump = "major"; $why = "есть несовместимые изменения"
    } elseif ($all | Where-Object { $_ -match "^(Фича|feat)|feature/" }) {
        $Bump = "minor"; $why = "есть новые возможности"
    } else {
        $Bump = "patch"; $why = "только исправления"
    }
}
$next = switch ($Bump) {
    "major" { "{0}.0.0" -f ($v.Major + 1) }
    "minor" { "{0}.{1}.0" -f $v.Major, ($v.Minor + 1) }
    "patch" { "{0}.{1}.{2}" -f $v.Major, $v.Minor, ($v.Build + 1) }
}
$tag = "v$next"
if (git tag -l $tag) { Fail "Тег $tag уже есть" }

Write-Host ""
Write-Host "Было: $last   Будет: $tag   ($Bump — $why)" -ForegroundColor Yellow
Write-Host "Что войдёт:"
$changes | ForEach-Object { Write-Host "   • $_" }
Write-Host ""
if ($DryRun) { Write-Host "Это пробный запуск (-DryRun) — ничего не изменено."; exit 0 }

$answer = Read-Host "Выпустить ${tag}? (y/n)"
if ($answer -ne "y") { exit 0 }

Step "Версия $next в dev"
Set-Content -NoNewline -Encoding ascii firmware/VERSION $next
$srv = "server/server.py"
$text = [System.IO.File]::ReadAllText((Resolve-Path $srv))
$text = [regex]::Replace($text, '(?m)^__version__ = "[^"]*"', "__version__ = `"$next`"", 1)
[System.IO.File]::WriteAllText((Resolve-Path $srv), $text, (New-Object System.Text.UTF8Encoding $false))
Run add firmware/VERSION $srv
Run commit -q -m "Версия $next"
Run push -q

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
Step "Готово: $tag. Роутер на dev подхватит изменения сам; прошивка — .\deploy.ps1 -Firmware"
