# Starts the game in Dolphin, unpacked in dolphin\Dolphin-x64. The virtual SD card is the folder
# dolphin\Dolphin-x64\User\Load\WiiSDSync; put your ROM there as goldeneye\baserom.u.z64.
$dol = Join-Path $PSScriptRoot 'ge-wii\ge-wii.dol'
if (-not (Test-Path $dol)) { throw "$dol does not exist; run .\setup.ps1 first" }
$options = @('-e', "`"$dol`"", '-C', 'Dolphin.Core.WiiSDCard=True', '-C', 'Dolphin.Core.WiiSDCardEnableFolderSync=True',
    '-C', 'Dolphin.Core.SIDevice0=6') # a GameCube controller in port 1
Start-Process (Join-Path $PSScriptRoot 'dolphin\Dolphin-x64\Dolphin.exe') -ArgumentList $options
