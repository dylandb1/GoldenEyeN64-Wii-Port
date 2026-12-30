# Makes the folder sd-card. Copy the two folders in it to your SD card or USB drive.
$card = "$PSScriptRoot\sd-card"
if (-not (Test-Path "$PSScriptRoot\ge-wii\ge-wii.dol")) { throw 'The game has not been built yet: run .\setup.ps1 first.' }
New-Item -ItemType Directory -Force "$card\apps\goldeneye", "$card\goldeneye" | Out-Null
Copy-Item "$PSScriptRoot\ge-wii\ge-wii.dol" "$card\apps\goldeneye\boot.dol" -Force
Copy-Item "$PSScriptRoot\ge-wii\card\*" "$card\apps\goldeneye" -Force
# The co-op game, if you built it (.\build.ps1 ge-wii coop). It has its own icon and its own save.
if (Test-Path "$PSScriptRoot\ge-wii\ge-wii-coop.dol") {
    New-Item -ItemType Directory -Force "$card\apps\goldeneye-coop" | Out-Null
    Copy-Item "$PSScriptRoot\ge-wii\ge-wii-coop.dol" "$card\apps\goldeneye-coop\boot.dol" -Force
    Copy-Item "$PSScriptRoot\ge-wii\coop\card\*" "$card\apps\goldeneye-coop" -Force
}
# With an empty log.txt the game writes its messages to the card. You may remove it.
if (-not (Test-Path "$card\goldeneye\log.txt")) { New-Item -ItemType File "$card\goldeneye\log.txt" | Out-Null }
if (Test-Path "$PSScriptRoot\baserom.u.z64") {
    Copy-Item "$PSScriptRoot\baserom.u.z64" "$card\goldeneye" -Force
} else {
    Write-Host 'Your ROM is missing: add it yourself as sd-card\goldeneye\baserom.u.z64.'
}
Write-Host 'Done. Copy the two folders in sd-card to your SD card.'
