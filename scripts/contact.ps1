# Junta las capturas de una prueba en una sola imagen: .\contact.ps1 run42
param([string]$Name,[int]$Cols=3)
$Root=Split-Path $PSScriptRoot -Parent; Add-Type -AssemblyName System.Drawing
$f=@(Get-ChildItem "$Root\tmp" -Filter "$Name-*.png" | Where-Object { $_.BaseName -notmatch 'sheet' } | Sort-Object { [double](($_.BaseName -split '-')[-1] -replace ',','.') })
$w=440;$h=326;$rows=[math]::Ceiling($f.Count/$Cols); $b=New-Object Drawing.Bitmap ($w*$Cols),($h*$rows); $g=[Drawing.Graphics]::FromImage($b); $font=New-Object Drawing.Font 'Arial',14
for($i=0;$i -lt $f.Count;$i++){ $im=[Drawing.Image]::FromFile($f[$i].FullName); $x=($i%$Cols)*$w; $y=[math]::Floor($i/$Cols)*$h; $g.DrawImage($im,$x,$y,$w,$h); $g.DrawString(($f[$i].BaseName -split '-')[-1],$font,[Drawing.Brushes]::Red,$x+4,$y+24); $im.Dispose() }
$g.Dispose(); $b.Save("$Root\tmp\$Name-sheet.png"); $b.Dispose(); "$Root\tmp\$Name-sheet.png"
