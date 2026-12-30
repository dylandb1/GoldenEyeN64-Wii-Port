#!/bin/sh
# Makes the folder sd-card. Copy the two folders in it to your SD card or USB drive.
set -e
cd "$(dirname "$0")"
if [ ! -e ge-wii/ge-wii.dol ]; then
    echo "The game has not been built yet: run ./setup.sh first." >&2
    exit 1
fi
mkdir -p sd-card/apps/goldeneye sd-card/goldeneye
cp ge-wii/ge-wii.dol sd-card/apps/goldeneye/boot.dol
cp ge-wii/card/* sd-card/apps/goldeneye/
# The co-op game, if you built it (./build.sh ge-wii coop). It has its own icon and its own save.
if [ -e ge-wii/ge-wii-coop.dol ]; then
    mkdir -p sd-card/apps/goldeneye-coop
    cp ge-wii/ge-wii-coop.dol sd-card/apps/goldeneye-coop/boot.dol
    cp ge-wii/coop/card/* sd-card/apps/goldeneye-coop/
fi
# With an empty log.txt the game writes its messages to the card. You may remove it.
[ -e sd-card/goldeneye/log.txt ] || : > sd-card/goldeneye/log.txt
if [ -e baserom.u.z64 ]; then
    cp baserom.u.z64 sd-card/goldeneye/
else
    echo "Your ROM is missing: add it yourself as sd-card/goldeneye/baserom.u.z64."
fi
echo "Done. Copy the two folders in sd-card to your SD card."
