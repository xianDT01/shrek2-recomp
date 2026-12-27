# ELF -> C++. El mapa de funciones sale de los simbolos del propio juego; se completa con
# las zonas sin nombre, se recompila en una carpeta temporal y se copia a generated\ solo lo que cambie.
param([string[]]$NoStub = @())   # nombres que NO deben sustituirse por el runtime

. "$PSScriptRoot\env.ps1"
$ErrorActionPreference = 'Continue'
$Tools = "$Root\build\ps2recomp"
$Elf   = "$Root\game\SHREK2.ELF"
$Utf8  = New-Object Text.UTF8Encoding $false

& "$Tools\ps2xAnalyzer\ps2_analyzer.exe" $Elf "$Root\analysis\analyzer.toml" *> "$Root\tmp\analyzer.log"
if ($LASTEXITCODE -ne 0) { throw 'ps2_analyzer fallo' }

$map = @{}; $keep = @{}
$m = [regex]::Match([IO.File]::ReadAllText("$Root\analysis\analyzer.toml"), '(?ms)^stubs\s*=\s*\[(.*?)^?\]')
foreach ($s in [regex]::Matches($m.Groups[1].Value, '"(\w+)@0x([0-9A-Fa-f]+)"')) { $map[[Convert]::ToUInt32($s.Groups[2].Value, 16)] = $s.Groups[1].Value }
foreach ($line in [IO.File]::ReadLines("$Root\config\stubs-extra.txt")) {
    if ($line -match '^(\w+)@0x([0-9A-Fa-f]+)') { $map[[Convert]::ToUInt32($Matches[2], 16)] = $Matches[1] }
    elseif ($line -match '^-0x([0-9A-Fa-f]+)')  { $a = [Convert]::ToUInt32($Matches[1], 16); $map.Remove($a); $keep[$a] = 1 }
}
foreach ($a in @($map.Keys)) { if ($NoStub -contains $map[$a]) { $map.Remove($a); $keep[$a] = 1 } }

Add-Type -Path "$PSScriptRoot\Symbols.cs"
Add-Type -Path "$PSScriptRoot\FunctionGaps.cs"
$Csv = "$Root\analysis\shrek2_functions.full.csv"
[Symbols]::Run($Elf, "$Root\analysis\shrek2_functions.csv")
[FunctionGaps]::Run("$Root\analysis\shrek2_functions.csv", $Elf, $Csv)
"stubs: $($map.Count); originales a proposito: $($keep.Count)"

$list  = ($map.Keys | Sort-Object | ForEach-Object { '  "{0}@0x{1:X8}",' -f $map[$_], $_ }) -join "`n"
$new   = "$Root\tmp\generated-new"
$slash = $Root -replace '\\', '/'
[IO.File]::WriteAllText("$Root\analysis\shrek2.build.toml", @"
[general]
input = "$slash/game/SHREK2.ELF"
output = "$slash/tmp/generated-new"
ghidra_output = "$($Csv -replace '\\', '/')"
single_file_output = false
patch_syscalls = false
patch_cop0 = true
patch_cache = true
stubs = [
$list
]
# El recompilador sustituye por el nombre aunque no este en stubs; estas se quedan con el codigo del juego.
keep_original = [$(($keep.Keys | Sort-Object | ForEach-Object { '"0x{0:X8}"' -f $_ }) -join ', ')]
untracked_stubs = []
skip = []
"@, $Utf8)

if (Test-Path $new) { [IO.Directory]::Delete($new, $true) }
New-Item -ItemType Directory -Force $new, "$Root\generated" | Out-Null
& "$Tools\ps2xRecomp\ps2_recomp.exe" "$Root\analysis\shrek2.build.toml" *> "$Root\tmp\recomp.log"
if ($LASTEXITCODE -ne 0) { throw 'ps2_recomp fallo; ver tmp\recomp.log' }
Add-Type @'
using System; using System.IO; using System.Collections.Generic; using System.Threading; using System.Threading.Tasks;
public static class TreeSync {
  static bool Same(string a, string b) {
    if (!File.Exists(b) || new FileInfo(a).Length != new FileInfo(b).Length) return false;
    byte[] x = File.ReadAllBytes(a), y = File.ReadAllBytes(b);
    for (int i = 0; i < x.Length; i++) if (x[i] != y[i]) return false;
    return true;
  }
  public static string Run(string src, string dst) {
    int changed = 0, removed = 0; var keep = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
    var files = Directory.GetFiles(src);
    foreach (var f in files) keep.Add(Path.GetFileName(f));
    Parallel.ForEach(files, new ParallelOptions { MaxDegreeOfParallelism = 8 }, f => {
      var t = Path.Combine(dst, Path.GetFileName(f));
      if (!Same(f, t)) { File.Copy(f, t, true); File.SetLastWriteTimeUtc(t, DateTime.UtcNow); Interlocked.Increment(ref changed); }
    });
    foreach (var f in Directory.GetFiles(dst)) if (!keep.Contains(Path.GetFileName(f))) { File.Delete(f); removed++; }
    return files.Length + " archivos; cambiados " + changed + "; retirados " + removed;
  }
}
'@
[TreeSync]::Run($new, "$Root\generated")
[IO.Directory]::Delete($new, $true)
