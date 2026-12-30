# Records the sound as wav files (without the computer playing anything): the menu and a few levels at the same time.
# Result: build\sound\<name>-*.wav and .log. -Normal runs at the speed of a Wii.
param([string[]]$What = @('menu', '33', '34'), [int]$Seconds = 26, [switch]$Normal)
. "$PSScriptRoot\dolphin.ps1"
$sound = "$root\ge-wii\build\sound"; New-Item -ItemType Directory -Force $sound | Out-Null
$slot = 0
$jobs = @(foreach ($name in $What) {
    $slot++
    $lines = if ($name -eq 'menu') { Get-Content "$root\ge-wii\tests\menu.txt" } else {
        @("level $name", 'show 30 60') + $skipIntro + 'stick 700 200 0 70', 'button 960 60 2000', 'stick 1020 200 0 70', 'button 1580 60 2000' }
    Start-Test $slot $name $lines 'ge-wii.dol' 1 @("Core.EmulationSpeed=$([int][bool]$Normal)", 'DSP.DumpAudio=True', 'DSP.DumpAudioSilent=True', 'DSP.Backend="No Audio Output"') })
Wait-Tests $jobs $Seconds
foreach ($j in $jobs) {
    Get-Report $j "$sound\$($j.Name).log"
    Get-ChildItem "$($j.Dir)\Dump\Audio" -Filter '*.wav' -ErrorAction Ignore | ForEach-Object {
        "  $($_.Name) $($_.Length)"; Copy-Item $_.FullName "$sound\$($j.Name)-$($_.BaseName).wav" -Force }
}
