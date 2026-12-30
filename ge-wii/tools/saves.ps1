# Tests saving: starts twice with the same virtual card. The second time the save has to be read back.
. "$PSScriptRoot\dolphin.ps1"
foreach ($sync in 'True', 'False') {
    $job = Start-Test 1 "card from folder: $sync" (Get-Content "$root\ge-wii\tests\save.txt") 'ge-wii.dol' 1 @("Core.WiiSDCardEnableFolderSync=$sync")
    Wait-Tests $job 20
    Get-Report $job "$out\saves-$sync.log"
    Get-Content "$out\saves-$sync.log" | Select-String 'save|saving|ROM loaded|menu 5|level 33' | ForEach-Object { '  ' + ($_.Line -replace '.*OSREPORT..', '') }
}
