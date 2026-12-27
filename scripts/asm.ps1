# Muestra el ensamblador de la funcion que contiene cada direccion, y quien la llama.
#   .\scripts\asm.ps1 0x2B94F8 0x2B952C [-Max 80] [-Callers]
param([Parameter(Mandatory, ValueFromRemainingArguments)][string[]]$Addr, [int]$Max = 80, [switch]$Callers)

$Root = Split-Path $PSScriptRoot -Parent
$sdk = @{}
[regex]::Matches([IO.File]::ReadAllText("$Root\analysis\shrek2.build.toml"), '"(\w+)@0x([0-9A-F]+)"') |
    ForEach-Object { $sdk[[Convert]::ToUInt32($_.Groups[2].Value, 16)] = $_.Groups[1].Value }
$funcs = foreach ($line in [IO.File]::ReadLines("$Root\analysis\shrek2_functions.full.csv")) {
    if ($line -match '^"?(\w+)"?,"?0x([0-9A-Fa-f]+)"?,"?0x([0-9A-Fa-f]+)') {
        [pscustomobject]@{ N = $Matches[1]; S = [Convert]::ToUInt32($Matches[2], 16); E = [Convert]::ToUInt32($Matches[3], 16) }
    }
}
$names = @{}; foreach ($f in $funcs) { $names[$f.S] = $f.N }
$elf = [IO.File]::ReadAllBytes("$Root\game\SHREK2.ELF")
$textOff = 0
$shoff = [BitConverter]::ToUInt32($elf, 0x20)
for ($i = 1; $i -lt 6 -and -not $textOff; $i++) {
    $h = $shoff + $i * 40
    if ([BitConverter]::ToUInt32($elf, $h + 12) -eq 0x100000) { $textOff = [BitConverter]::ToUInt32($elf, $h + 16) }
}

foreach ($x in $Addr) {
    $a = [Convert]::ToUInt32(($x -replace '^0x', ''), 16)
    $f = $funcs | Where-Object { $_.S -le $a -and $_.E -gt $a } | Select-Object -First 1
    if (-not $f) { "##### {0:X}: sin funcion" -f $a; continue }
    "##### {0} {1} [{2:X}-{3:X}] contiene {4:X}" -f $f.N, $sdk[$f.S], $f.S, $f.E, $a
    $lines = Get-Content (Get-ChildItem "$Root\generated\*_0x$('{0:x}' -f $f.S).cpp" | Select-Object -First 1).FullName |
        Select-String '^\s*// (0x[0-9a-f]+): 0x[0-9a-f]+\s+(.*)$' | ForEach-Object {
            $p = [Convert]::ToUInt32($_.Matches[0].Groups[1].Value.Substring(2), 16); $t = $_.Matches[0].Groups[2].Value
            if ($t -match 'func_([0-9A-F]+)') { $n = $names[[Convert]::ToUInt32($Matches[1], 16)]; if ($n) { $t += "   <$n>" } }
            [pscustomobject]@{ P = $p; T = ('{0}{1:X}  {2}' -f $(if ($p -eq $a) { '>' } else { ' ' }), $p, $t) }
        }
    $at = 0; for ($i = 0; $i -lt $lines.Count; $i++) { if ($lines[$i].P -le $a) { $at = $i } }
    $from = [math]::Max(0, [math]::Min($at - [int]($Max / 2), $lines.Count - $Max))
    $lines | Select-Object -Skip $from -First $Max | ForEach-Object T
    if ($Callers) {
        $op = [uint32](0x0C000000 -bor ($f.S -shr 2)); $hits = @()
        for ($o = 0; $o -lt 0x1F6F74; $o += 4) { if ([BitConverter]::ToUInt32($elf, $textOff + $o) -eq $op) { $hits += '{0:X}' -f (0x100000 + $o) } }
        "llamada desde: $($hits -join ' ')"
    }
}
