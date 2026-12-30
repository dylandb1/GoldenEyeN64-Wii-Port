# Lets the test player play at random and looks for crashes. Five at a time, as fast as the computer can.
# Example: .\ge-wii\tools\wander.ps1 33,34,35 -Seconds 50 -Seed 7        one player
#          .\ge-wii\tools\wander.ps1 -Scripts together,map1 -Pads 4      more players: menu from the script, then wander
# By default this uses the strict build; make that first with: bash ge-wii/tools/mk.sh misaligned
param([int[]]$Levels = @(), [string[]]$Scripts = @(), [int]$Seconds = 50, [int]$Seed = 7, [int]$Remote = 1, [int]$Pads = 1,
      [string]$Dol = 'build/misaligned/ge-wii.elf', [int]$AtOnce = 5)
. "$PSScriptRoot\dolphin.ps1"
$work = @($Levels | ForEach-Object { @{ Name = "w$_-$Seed"; Lines = @("level $_") + $skipIntro + "wander $Seed 420 $Remote" } }) +
        @($Scripts | ForEach-Object { @{ Name = "w$_-$Pads-$Seed"; Lines = @(Get-Content "$root\ge-wii\tests\$_.txt" | Where-Object { $_ -notmatch '^(show|stop)' }) + "wander $Seed 1700 0" } })
for ($i = 0; $i -lt $work.Count; $i += $AtOnce) {
    $slot = 10
    $jobs = @(foreach ($w in $work[$i..([math]::Min($i + $AtOnce, $work.Count) - 1)]) {
        $slot++; Start-Test $slot $w.Name ($w.Lines + 'show 300 500') $Dol $Pads })
    Wait-Tests $jobs $Seconds
    foreach ($j in $jobs) {
        Get-Report $j "$out\$($j.Name).log"
        & "$PSScriptRoot\overview.ps1" "$($j.Dir)\Dump\Frames" "$out\$($j.Name).png" | Out-Null
    }
}
