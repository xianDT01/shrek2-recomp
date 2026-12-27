# Guarda en patches\ los cambios hechos en third_party\PS2Recomp y comprueba que, aplicados
# sobre una copia limpia, dan los mismos archivos. Cada archivo pertenece a un solo parche;
# los que aun no tienen parche van al ultimo.
. "$PSScriptRoot\env.ps1"
$ErrorActionPreference = 'Continue'
$Repo  = "$Root\third_party\PS2Recomp"
$Check = "$Root\tmp\patch-check"
$patches = Get-ChildItem "$Root\patches" -Filter '*.patch' | Sort-Object Name

git -C $Repo ls-files --others --exclude-standard | ForEach-Object { git -C $Repo add -N -- $_ }
$changed = @(git -C $Repo diff --name-only)
$owner = @{}
foreach ($p in $patches) {
    foreach ($m in [regex]::Matches([IO.File]::ReadAllText($p.FullName), '(?m)^diff --git a/(\S+)')) { $owner[$m.Groups[1].Value] = $p.FullName }
}
foreach ($f in $changed) { if (-not $owner.ContainsKey($f)) { $owner[$f] = $patches[-1].FullName; "nuevo en $($patches[-1].Name): $f" } }
foreach ($p in $patches) {
    $files = @($changed | Where-Object { $owner[$_] -eq $p.FullName })
    if ($files.Count -eq 0) { "sin cambios: $($p.Name) (se deja como estaba)"; continue }
    git -C $Repo diff "--output=$($p.FullName)" -- $files
}

if (Test-Path $Check) { throw "$Check ya existe; revisalo antes de seguir" }
git -C $Repo worktree add --detach --quiet $Check HEAD
$bad = 0
foreach ($p in $patches) {
    git -C $Check apply --whitespace=nowarn $p.FullName
    if ($LASTEXITCODE -ne 0) { "NO APLICA: $($p.Name)"; $bad++ }
}
foreach ($f in $changed) {
    $a = [IO.File]::ReadAllText("$Repo\$f").Replace("`r", '')
    $b = if (Test-Path "$Check\$f") { [IO.File]::ReadAllText("$Check\$f").Replace("`r", '') } else { '' }
    if ($a -cne $b) { "DISTINTO: $f"; $bad++ }
}
git -C $Repo worktree remove --force $Check
"$($changed.Count) archivos comparados; $bad problemas"
if ($bad) { exit 1 }