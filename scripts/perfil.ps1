# Mide en que se va el tiempo del juego que esta abierto: .\perfil.ps1 -Seconds 8 -Name x  (necesita tools\bin\sampler.exe)
param([double]$Seconds = 8, [string]$Name = 'perfil', [int]$Top = 14)
. "$PSScriptRoot\env.ps1"
$exe = "$Root\build\game\ps2xRuntime\ps2EntryRunner.exe"; $out = "$Root\tmp\$Name.prof"; $sym = "$Root\tmp\simbolos.txt"
$p = Get-Process ps2EntryRunner -ErrorAction Stop | Where-Object Path -eq $exe | Select-Object -First 1
& "$Root\tools\bin\sampler.exe" $p.Id $Seconds $out
if (-not (Test-Path $sym) -or (Get-Item $sym).LastWriteTime -lt (Get-Item $exe).LastWriteTime) { cmd /c "llvm-nm -C -n --defined-only `"$exe`" > `"$sym`"" }
Add-Type -TypeDefinition @"
using System; using System.IO; using System.Linq; using System.Collections.Generic; using System.Globalization;
public static class Perfil { public static List<string> Run(string sym, string prof, int top) {
 var a = new List<ulong>(); var n = new List<string>();
 foreach (var l in File.ReadLines(sym)) { if (l.Length < 20) continue; ulong v; if (!ulong.TryParse(l.Substring(0, l.IndexOf(' ')), NumberStyles.HexNumber, null, out v)) continue; var r = l.Substring(l.IndexOf(' ') + 1); if (r[0] != 't' && r[0] != 'T') continue; if (r.Substring(2) == ".text") continue; a.Add(v - 0x140000000UL); n.Add(r.Substring(2)); }
 var res = new List<string>(); var T = new Dictionary<string, double>(); var H = new Dictionary<string, Dictionary<string, int>>();
 foreach (var l in File.ReadLines(prof)) { var s = l.Split(' '); if (s[0] == "W") { int w; var k = "        Windows: " + s[2]; H[s[1]].TryGetValue(k, out w); H[s[1]][k] = w + int.Parse(s[3]); continue; } if (s[0] == "T") { T[s[1]] = double.Parse(s[2], CultureInfo.InvariantCulture); H[s[1]] = new Dictionary<string, int>(); continue; }
  ulong v = ulong.Parse(s[2], NumberStyles.HexNumber); string name = "(sistema)"; bool sys = (v >> 40) != 0; v &= (1UL << 40) - 1; if (v != 0) { int i = a.BinarySearch(v); if (i < 0) i = ~i - 1; name = i >= 0 ? n[i] : "?"; } if (sys) name = "[Windows] <- " + name; if (name.Length > 110) name = name.Substring(0, 110); int c; H[s[1]].TryGetValue(name, out c); H[s[1]][name] = c + int.Parse(s[3]); }
 foreach (var t in T.OrderByDescending(x => x.Value).Take(5)) { if (t.Value < 0.2) break; double tot = H[t.Key].Where(x => !x.Key.StartsWith("        ")).Sum(x => x.Value); res.Add("== hilo " + t.Key + " CPU " + t.Value.ToString("0.0") + " s"); foreach (var h in H[t.Key].OrderByDescending(x => x.Value).Take(top)) res.Add((100 * h.Value / tot).ToString("0.0").PadLeft(6) + "% " + h.Key); }
 return res; } }
"@
[Perfil]::Run($sym, $out, $Top)
