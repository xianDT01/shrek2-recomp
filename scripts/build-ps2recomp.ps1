# Clona (si falta) y compila PS2Recomp con LLVM-MinGW.
. "$PSScriptRoot\env.ps1"

$Commit = 'd21b8ac6cdb50e76e9f5417619cc07d5b4b4dac9'
$Src    = "$Root\third_party\PS2Recomp"
$Build  = "$Root\build\ps2recomp"

if (-not (Test-Path "$Src\.git")) {
    git clone --recurse-submodules https://github.com/ran-j/PS2Recomp.git $Src
    git -C $Src checkout $Commit
    git -C $Src submodule update --init --recursive
}

# Parches propios sobre PS2Recomp (solo se aplican si aun no lo estan).
Get-ChildItem "$Root\patches\*.patch" -ErrorAction SilentlyContinue | ForEach-Object {
    git -C $Src apply --reverse --check $_.FullName 2>$null
    if ($LASTEXITCODE -ne 0) {
        git -C $Src apply $_.FullName
        if ($LASTEXITCODE -ne 0) { throw "No se pudo aplicar $($_.Name)" }
    }
}

$Deps = Get-ChildItem "$Build\_deps" -Directory -Filter '*-src' -ErrorAction SilentlyContinue |
    ForEach-Object { '-DFETCHCONTENT_SOURCE_DIR_{0}={1}' -f ($_.Name -replace '-src$', '').ToUpper(), ($_.FullName -replace '\\', '/') }
cmake -S $Src -B $Build -G Ninja $Deps `
    -DCMAKE_BUILD_TYPE=Release `
    "-DCMAKE_POLICY_VERSION_MINIMUM=3.5" `
    -DCMAKE_POLICY_DEFAULT_CMP0069=NEW `
    -DPS2X_BUILD_STUDIO=OFF `
    "-DPS2X_RUNTIME_COMPILE_OPTIONS=-O3;-march=x86-64-v3;-ffp-contract=off" `
    -DPS2X_ENABLE_LTO=OFF `
    -DPS2X_ENABLE_FFMPEG=OFF
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

cmake --build $Build --parallel 8 -- -k 0
exit $LASTEXITCODE
