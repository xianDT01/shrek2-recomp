# Arranca el juego recompilado.
#   .\scripts\run-game.ps1                 -> normal, hasta que se cierre la ventana
#   .\scripts\run-game.ps1 -Seconds 20     -> prueba: guarda registro y capturas de SU ventana y lo cierra
#   .\scripts\run-game.ps1 -Seconds 40 -Keys "20=ENTER","24.5=X:3"  -> ademas pulsa teclas (solo en SU ventana);
#                                             "X:3" la mantiene pulsada 3 segundos
param([int]$Seconds = 0, [double[]]$ShotAt = @(5, 10, 18), [string]$Name = 'run', [string[]]$Keys = @(), [string[]]$Settings = @(), [switch]$KeepCard)

$Root = Split-Path $PSScriptRoot -Parent
$Exe  = "$Root\build\game\ps2xRuntime\ps2EntryRunner.exe"
$Elf  = "$Root\game\SHREK2.ELF"
$Out  = "$Root\tmp\$Name"
if (-not (Test-Path $Exe)) { throw "No existe ${Exe}: compila antes con build-game.ps1" }

if ($Seconds -le 0) { & $Exe $Elf; exit $LASTEXITCODE }

Add-Type -AssemblyName System.Drawing
Add-Type @'
using System; using System.Runtime.InteropServices;
public static class WinShot {
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr dc, uint f);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern bool IsIconic(IntPtr h);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int how);
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr after, int x, int y, int w, int hh, uint f);
}
'@

# De una en una, tambien con las pruebas del port de MotoGP 3, que usa este mismo turno: la velocidad se mide sin compania.
$turno = New-Object Threading.Mutex $false, 'Local\recomp-prueba'
try { $mio = $turno.WaitOne(90000) } catch [Threading.AbandonedMutexException] { $mio = $true }
if (-not $mio) { 'aviso: otra prueba sigue en marcha; la velocidad medida puede salir baja' }

$env:PS2X_TRACE = '1'
$Card = "$Root\tmp\cards\$Name\mc0"  # tarjeta de memoria propia y vacia: la de verdad (game\mc0) no se toca; -KeepCard sigue con la de la prueba anterior
if ((Test-Path $Card) -and -not $KeepCard) { Remove-Item $Card -Recurse -Force }
$null = New-Item -ItemType Directory -Force $Card; $env:PS2X_MC_DIR = $Card
$Settings | Out-File "$Root\tmp\cards\$Name\ajustes.ini" -Encoding ascii; $env:PS2X_SETTINGS = "$Root\tmp\cards\$Name\ajustes.ini"  # y sus propios ajustes: "detail=4"
$env:PS2X_NO_GAMEPAD = '1'  # lo que se pulse en un mando de verdad no debe colarse en la prueba
$p = Start-Process $Exe -ArgumentList "`"$Elf`"" -WorkingDirectory "$Root\game" -PassThru -NoNewWindow `
    -RedirectStandardOutput "$Out.log" -RedirectStandardError "$Out.err"
$null = $p.Handle
$sw = [Diagnostics.Stopwatch]::StartNew()
# Codigo virtual y de barrido de cada tecla del mando (ver Pad.cpp).
$KeyCodes = @{ W = 0x57, 0x11; A = 0x41, 0x1E; S = 0x53, 0x1F; D = 0x44, 0x20; ENTER = 0x0D, 0x1C; X = 0x58, 0x2D; Z = 0x5A, 0x2C; C = 0x43, 0x2E; V = 0x56, 0x2F
               Q = 0x51, 0x10; E = 0x45, 0x12; ESC = 0x1B, 0x01; F1 = 0x70, 0x3B; F11 = 0x7A, 0x57
               UP = 0x26, 0x148; DOWN = 0x28, 0x150; LEFT = 0x25, 0x14B; RIGHT = 0x27, 0x14D
               I = 0x49, 0x17; J = 0x4A, 0x24; K = 0x4B, 0x25; L = 0x4C, 0x26; N = 0x4E, 0x31; B = 0x42, 0x30; P = 0x50, 0x19
               N0 = 0x60, 0x52; N4 = 0x64, 0x4B; N6 = 0x66, 0x4D; N8 = 0x68, 0x48 }
$steps = @($ShotAt | Where-Object { $_ -lt $Seconds } | ForEach-Object { [pscustomobject]@{ T = $_; Key = $null } })
foreach ($k in ($Keys | Where-Object { $_ })) {
    $at, $key = $k -split '='; $key, $hold = $key -split ':'
    $inv = [Globalization.CultureInfo]::InvariantCulture
    $at = [double]::Parse($at, $inv); $hold = if ($hold) { [double]::Parse($hold, $inv) } else { 0.15 }
    $steps += [pscustomobject]@{ T = $at; Key = $key.ToUpper(); Down = $true }
    $steps += [pscustomobject]@{ T = $at + $hold; Key = $key.ToUpper(); Down = $false }
}
foreach ($step in ($steps | Sort-Object T)) {
    $t = $step.T
    while (-not $p.HasExited -and $sw.Elapsed.TotalSeconds -lt $t) { Start-Sleep -Milliseconds 15 }
    if ($p.HasExited) { break }
    $p.Refresh()
    if ($p.MainWindowHandle -eq 0) { "t=$t s: sin ventana"; continue }
    if ($step.Key) {
        $vk, $scan = $KeyCodes[$step.Key]
        $l = 1 -bor (($scan -band 0xFF) -shl 16) -bor (($scan -shr 8) -shl 24)
        if (-not $step.Down) { [void][WinShot]::PostMessage($p.MainWindowHandle, 0x101, [IntPtr]$vk, [IntPtr]([int64]$l -bor 0xC0000000L)); continue }
        [void][WinShot]::PostMessage($p.MainWindowHandle, 0x100, [IntPtr]$vk, [IntPtr]$l)
        "t=$t s: tecla $($step.Key)"; continue
    }
    if ([WinShot]::IsIconic($p.MainWindowHandle)) { # minimizada no se puede capturar: vuelve detras de todo, sin quitar el foco
        [void][WinShot]::ShowWindow($p.MainWindowHandle, 4); [void][WinShot]::SetWindowPos($p.MainWindowHandle, [IntPtr]1, 0, 0, 0, 0, 0x13); Start-Sleep -Milliseconds 200
    }
    $r = New-Object WinShot+RECT
    [void][WinShot]::GetWindowRect($p.MainWindowHandle, [ref]$r)
    $bmp = New-Object Drawing.Bitmap ($r.R - $r.L), ($r.B - $r.T)
    $g = [Drawing.Graphics]::FromImage($bmp); $dc = $g.GetHdc()
    [void][WinShot]::PrintWindow($p.MainWindowHandle, $dc, 2)
    $g.ReleaseHdc($dc); $bmp.Save("$Out-$t.png"); $g.Dispose(); $bmp.Dispose()
    "t=$t s: captura $Out-$t.png  CPU=$([math]::Round($p.TotalProcessorTime.TotalSeconds,1)) s  RAM=$([math]::Round($p.WorkingSet64/1MB)) MB"
}
while (-not $p.HasExited -and $sw.Elapsed.TotalSeconds -lt $Seconds) { Start-Sleep -Milliseconds 100 }
if ($p.HasExited) { "TERMINO SOLO a los $([math]::Round($sw.Elapsed.TotalSeconds,1)) s, codigo 0x{0:X}" -f $p.ExitCode }
else { Stop-Process -Id $p.Id -Force; $p.WaitForExit(); "cerrado tras $Seconds s" }
if ($mio) { $turno.ReleaseMutex() }

# Resumen: salta el arranque de raylib y agrupa las lineas repetidas.
function Show-Log($file, $max) {
    $prev = $null; $n = 0; $shown = 0
    foreach ($line in (@(Get-Content $file) + "`0")) {
        if ($line -match '^INFO: |^\s*$|^INFO:  ') { continue }
        $key = $line -replace 'dma=\d+ gif=\d+ vif=\d+', ''
        if ($key -eq $prev) { $n++; $last = $line; continue }
        if ($n -gt 0) { "      (x$($n + 1)) $($last.Substring(0, [math]::Min(330, $last.Length)))" }
        if ($line -eq "`0" -or ++$shown -gt $max) { break }
        $line.Substring(0, [math]::Min(330, $line.Length)); $prev = $key; $n = 0
    }
}
"=== log ==="; Show-Log "$Out.log" 60
"=== err ==="; Show-Log "$Out.err" 60
