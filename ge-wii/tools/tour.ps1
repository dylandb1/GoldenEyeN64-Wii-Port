# Jumps to 36 places in each level and puts the frames on one sheet: build\levels\t<level>.png (needs Python with Pillow).
# A name instead of a number runs tests\<name>.txt and puts the shown frames on a sheet.
# -Coop plays the levels with two players: the first jumps around, the second stays at the start and shoots. -Difficulty 0 to 2 goes with it.
# Example: .\ge-wii\tools\tour.ps1 33,34 -Seconds 28       -Extra pink makes holes in the picture stand out.
param([string[]]$Levels, [int]$Seconds = 28, [int]$AtOnce = 5, [string[]]$Extra = @(), [int]$Skip = 0, [int]$Pads = 1,
      [string]$Name = 't', [string]$Dol = 'ge-wii.dol', [switch]$Coop, [int]$Difficulty = 0)
if ($Coop) { $Pads = 2; if ($Dol -eq 'ge-wii.dol') { $Dol = 'ge-wii-coop.dol' } }
. "$PSScriptRoot\dolphin.ps1"
for ($i = 0; $i -lt $Levels.Count; $i += $AtOnce) {
    $slot = 10
    $jobs = @(foreach ($l in $Levels[$i..([math]::Min($i + $AtOnce, $Levels.Count) - 1)]) {
        $slot++
        $script = "$root\ge-wii\tests\$l.txt"
        # A stop takes 40 frames; the picture is from 34 frames after the jump.
        $lines = if (Test-Path $script) { Get-Content $script }
            elseif ($Coop) { @("level $l", "coop $Difficulty", 'do 300 safe 0 1', 'do 300 safe 1 1', '2button 400 60 2000',
                '2stick 500 400 40 60', "tour 726 40 36 $Skip", 'show 50 200', 'stop 2200') }
            else { @("level $l") + $skipIntro + "tour 726 40 36 $Skip" + 'show 40 760' + 'stop 2200' }
        Start-Test $slot "$Name$l" (@($lines) + $Extra) $Dol $Pads })
    Wait-Tests $jobs $Seconds
    foreach ($j in $jobs) {
        Get-Report $j "$out\$($j.Name).log"
        python "$PSScriptRoot\sheet.py" "$($j.Dir)\Dump\Frames" "$out\$($j.Name).png"
    }
}
