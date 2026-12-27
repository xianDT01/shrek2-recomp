# Traduce los microprogramas de la VU1 y la VU0 que hay en el ejecutable del juego a C++ (generated-vu1\).
. "$PSScriptRoot\env.ps1"
$Tool = "$Root\tools\bin\vu1recomp.exe"
$Out  = "$Root\generated-vu1"
New-Item -ItemType Directory -Force $Out, (Split-Path $Tool) | Out-Null
clang++ -std=c++20 -O1 -Wall "$Root\vu1recomp\vu1recomp.cpp" -o $Tool
if ($LASTEXITCODE -ne 0) { exit 1 }
# El microprograma principal esta en .vutext (0x1F7F80 del fichero).
# Las rutinas mc2* se llaman por numero desde la lista de comandos: su direccion sale de los simbolos.
$Entries = Select-String "$Root\analysis\symbols.txt" -Pattern '^(0000[0-3][0-9A-F]{3}) \S+ \d (?!65521)\d+ mc2' | ForEach-Object { '+0x' + $_.Matches[0].Groups[1].Value } | Sort-Object -Unique
# mc2SetGlobals salta a una direccion calculada (0xC00 - 8 * n) segun cuantas palabras copia.
$Entries += '+0xC08', '+0xC10', '+0xC18'
# Los programas sueltos: dos de la VU0 (calculos y oclusion) y dos de la VU1 (particulas y sombras).
# Las entradas de la VU0 son los destinos de las instrucciones vcallms del ejecutable.
$Calls = Get-ChildItem "$Root\generated\*.cpp" | Select-String -Pattern 'vcallms\s+0x([0-9a-f]+)' | ForEach-Object { '0x' + $_.Matches[0].Groups[1].Value } | Sort-Object -Unique
$Calls = $Calls -join ','
$Entries += "vu0:0x24CD98:0:0x778:$Calls", "vu0:0x24C840:0x778:0x558:$Calls", 'vu1:0x24C490:0x3900:0x170', 'vu1:0x24C600:0x3900:0x240'
"entradas de la VU0: $Calls"
& $Tool "$Root\game\SHREK2.ELF" $Out 0x1F7F80 $Entries
exit $LASTEXITCODE