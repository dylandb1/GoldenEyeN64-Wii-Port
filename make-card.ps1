# Makes the folder that goes on the SD card or USB drive: ge-wii\build\card.
# Copy its contents to the card. Your own ROM has to be there as goldeneye\baserom.u.z64;
# if it is in this folder as baserom.u.z64, it is copied along.
$source = "$PSScriptRoot\ge-wii"; $card = "$source\build\card"
New-Item -ItemType Directory -Force "$card\apps\goldeneye", "$card\goldeneye" | Out-Null
Copy-Item "$source\ge-wii.dol" "$card\apps\goldeneye\boot.dol" -Force
Copy-Item "$source\card\*" "$card\apps\goldeneye" -Force
# With an empty log.txt the game writes its messages to the card. You may remove it.
if (-not (Test-Path "$card\goldeneye\log.txt")) { New-Item -ItemType File "$card\goldeneye\log.txt" | Out-Null }
if (Test-Path "$PSScriptRoot\baserom.u.z64") { Copy-Item "$PSScriptRoot\baserom.u.z64" "$card\goldeneye" -Force }
Get-ChildItem $card -Recurse -File | ForEach-Object { $_.FullName.Substring($card.Length + 1) }
