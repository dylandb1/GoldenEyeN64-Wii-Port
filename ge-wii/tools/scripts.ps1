# Runs up to four scripts from ge-wii\tests at the same time and reports crashes.
# Example: .\ge-wii\tools\scripts.ps1 idle,pause -Seconds 55     Result: build\levels\s-<name>.log and .png
param([string[]]$Names, [int]$Seconds = 50, [int]$Pads = 1, [string]$Dol = 'ge-wii.dol')
. "$PSScriptRoot\dolphin.ps1"
$slot = 0
$jobs = @(foreach ($name in $Names) { $slot++; Start-Test $slot $name (Get-Content "$root\ge-wii\tests\$name.txt") $Dol $Pads })
Wait-Tests $jobs $Seconds
foreach ($j in $jobs) {
    $log = "$out\s-$($j.Name).log"; Get-Report $j $log
    '  menu/level: ' + ((Get-Content $log | Select-String 'menu (-?\d+), level (\d+)' | ForEach-Object {
        $_.Matches[0].Groups[1].Value + '/' + $_.Matches[0].Groups[2].Value } | Select-Object -Unique) -join ' ')
    & "$PSScriptRoot\overview.ps1" "$($j.Dir)\Dump\Frames" "$out\s-$($j.Name).png" | Out-Null
}
