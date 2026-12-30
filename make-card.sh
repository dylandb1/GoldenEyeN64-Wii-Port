#!/bin/sh
# Makes the folder that goes on the SD card or USB drive: ge-wii/build/card.
# Copy its contents to the card. Your own ROM has to be there as goldeneye/baserom.u.z64;
# if it is in this folder as baserom.u.z64, it is copied along.
set -e
cd "$(dirname "$0")/ge-wii"
mkdir -p build/card/apps/goldeneye build/card/goldeneye
cp ge-wii.dol build/card/apps/goldeneye/boot.dol
cp card/* build/card/apps/goldeneye/
# With an empty log.txt the game writes its messages to the card. You may remove it.
[ -e build/card/goldeneye/log.txt ] || : > build/card/goldeneye/log.txt
if [ -e ../baserom.u.z64 ]; then cp ../baserom.u.z64 build/card/goldeneye/; fi
find build/card -type f
