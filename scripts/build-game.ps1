# Compila el C++ generado (generated\) junto con el runtime de PS2Recomp.
# -ConfigureOnly: solo prepara la compilacion.
param([switch]$ConfigureOnly, [int]$Jobs = 14, [string]$OptLevel = '-O1')

. "$PSScriptRoot\env.ps1"
$ErrorActionPreference = 'Continue'

$Src   = "$Root\third_party\PS2Recomp"
$Build = "$Root\build\game"
$Deps  = "$Root\build\ps2recomp\_deps"
$Slash = $Root -replace '\\', '/'

# Decodificador de video: compilacion LGPL de BtbN (enlazada desde ffmpeg.org) en tools\ffmpeg.
$Ffmpeg = Get-ChildItem "$Root\tools\ffmpeg" -Directory -ErrorAction SilentlyContinue | Select-Object -First 1
$FfmpegArgs = if ($Ffmpeg) {
    '-DPS2X_ENABLE_FFMPEG=ON', "-DPS2X_FFMPEG_ROOT=$($Ffmpeg.FullName -replace '\\', '/')"
} else { '-DPS2X_ENABLE_FFMPEG=OFF' }

cmake -S $Src -B $Build -G Ninja `
    -DCMAKE_BUILD_TYPE=Release `
    "-DCMAKE_CXX_FLAGS_RELEASE=$OptLevel -DNDEBUG" `
    "-DCMAKE_POLICY_VERSION_MINIMUM=3.5" `
    -DCMAKE_POLICY_DEFAULT_CMP0069=NEW `
    -DPS2X_BUILD_STUDIO=OFF -DPS2X_BUILD_TEST=OFF `
    -DPS2X_BUILD_RECOMP=OFF -DPS2X_BUILD_ANALYZER=OFF `
    -DPS2X_ENABLE_LTO=OFF $FfmpegArgs `
    -DPS2X_ENABLE_AGRESSIVE_LOGS=OFF `
    "-DPS2X_RUNTIME_COMPILE_OPTIONS=-O3;-march=x86-64-v3;-ffp-contract=off;-DPS2X_GS_COHERENT_TEXTURES" `
    "-DFETCHCONTENT_SOURCE_DIR_RAYLIB=$Deps\raylib-src" `
    "-DFETCHCONTENT_SOURCE_DIR_SDL3=$Deps\sdl3-src" `
    "-DFETCHCONTENT_SOURCE_DIR_IMGUI=$Deps\imgui-src" `
    "-DFETCHCONTENT_SOURCE_DIR_RLIMGUI=$Deps\rlimgui-src" `
    "-DPS2X_VU1_NATIVE_DIR=$(if (Test-Path "$Root\generated-vu1\vu1_table.cpp") { "$Slash/generated-vu1" })" `
    "-DPS2X_GENERATED_DIR=$Slash/generated"
if ($LASTEXITCODE -ne 0 -or $ConfigureOnly) { exit $LASTEXITCODE }

cmake --build $Build --target ps2EntryRunner --parallel $Jobs -- -k 0
$code = $LASTEXITCODE

# Bibliotecas de LLVM-MinGW que el .exe necesita al lado.
foreach ($dll in 'libc++.dll', 'libunwind.dll', 'libwinpthread-1.dll') {
    $from = Get-ChildItem (Split-Path $LlvmBin -Parent) -Recurse -Filter $dll |
        Where-Object FullName -match 'x86_64-w64-mingw32' | Select-Object -First 1
    if ($from) { Copy-Item $from.FullName "$Build\ps2xRuntime\" -Force }
}
exit $code
