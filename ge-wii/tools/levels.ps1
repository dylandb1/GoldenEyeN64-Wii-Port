# Tests levels: loads each level, walks and shoots a little, and reports errors and speed. Four at a time.
# Example: .\ge-wii\tools\levels.ps1 33,34,35 -Seconds 22
param([int[]]$Levels, [int]$Seconds = 22, [int]$AtOnce = 4, [string]$Extra = '', [string]$Dol = 'ge-wii.dol')
. "$PSScriptRoot\dolphin.ps1"
for ($i = 0; $i -lt $Levels.Count; $i += $AtOnce) {
    $slot = 0
    $jobs = @(foreach ($level in $Levels[$i..([math]::Min($i + $AtOnce, $Levels.Count) - 1)]) {
        $slot++
        $lines = @("level $level", 'show 30 60') + $skipIntro + @('stick 700 200 0 70', 'stick 900 60 60 0', 'button 960 60 2000',
            'stick 1020 200 0 70', 'stick 1220 60 -60 0', 'stick 1280 300 0 70', 'button 1580 60 2000', 'stick 1640 600 20 70') + $Extra.Split(';')
        Start-Test $slot "level$level" $lines $Dol })
    Wait-Tests $jobs $Seconds
    foreach ($j in $jobs) {
        $log = "$out\$($j.Name).log"; Get-Report $j $log; $text = Get-Content $log
        $time = $text | Select-String 'per frame (\d+) us translating' | ForEach-Object { [int]$_.Matches[0].Groups[1].Value } | Measure-Object -Maximum
        $late = $text | Select-String 'smooth: (\d+) of' | Select-Object -Skip 2 | ForEach-Object { [int]$_.Matches[0].Groups[1].Value } | Measure-Object -Sum
        "  heaviest second $($time.Maximum) us per frame, $($late.Sum) frames late"
        & "$PSScriptRoot\overview.ps1" "$($j.Dir)\Dump\Frames" "$out\$($j.Name).png" | Out-Null
    }
}
