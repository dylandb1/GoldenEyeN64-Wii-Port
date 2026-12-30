# Puts at most 12 evenly spread frames from a folder on one picture.
param([string]$Dir, [string]$Out)
Add-Type -AssemblyName System.Drawing
$total = @(Get-ChildItem $Dir -Filter 'framedump_*.png').Count
$b = New-Object Drawing.Bitmap 1600, 900
$g = [Drawing.Graphics]::FromImage($b)
$font = New-Object Drawing.Font 'Arial', 12
$count = [math]::Min(12, $total)
for ($k = 0; $k -lt $count; $k++) {
    $n = [math]::Round(1 + ($total - 2) * $k / [math]::Max(1, $count - 1))
    $file = "$Dir\framedump_$n.png"
    if (-not (Test-Path $file)) { continue }
    try { $i = [Drawing.Image]::FromFile($file) } catch { continue } # half written frame
    $x = ($k % 4) * 400; $y = [math]::Floor($k / 4) * 300
    $g.DrawImage($i, $x, $y, 398, 298)
    $g.DrawString("$n", $font, [Drawing.Brushes]::Yellow, $x + 4, $y + 4)
    $i.Dispose()
}
$b.Save($Out)
"$total frames"
