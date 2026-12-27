# Carga las herramientas portatiles del proyecto. Todo vive en el disco del repo.
# Uso:  . .\scripts\env.ps1
$Root = Split-Path $PSScriptRoot -Parent

function Find-Tool($pattern) {
    $hit = Get-ChildItem (Join-Path $Root $pattern) -ErrorAction SilentlyContinue | Select-Object -First 1
    if (-not $hit) { throw "Falta una herramienta: $pattern" }
    $hit.FullName
}

$LlvmBin  = Find-Tool 'tools\llvm\*\bin'
$CmakeBin = Find-Tool 'tools\cmake\*\bin'
$env:JAVA_HOME = Find-Tool 'tools\jdk\jdk-*'
$GhidraHome    = Find-Tool 'tools\ghidra\ghidra_*'

$env:PATH = @($LlvmBin, $CmakeBin, "$Root\tools\ninja", "$Root\tools\git\cmd", "$env:JAVA_HOME\bin", $env:PATH) -join ';'
$env:TEMP = "$Root\tmp"
$env:TMP  = "$Root\tmp"
$env:GIT_CONFIG_GLOBAL = "$Root\tools\gitconfig"
$env:CC  = 'clang'
$env:CXX = 'clang++'
