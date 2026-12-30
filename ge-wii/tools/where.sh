#!/bin/bash
# Translates addresses from a crash message to function and line. Usage: tools/where.sh [-m] <address>...
#   -m  addresses from the strict build (mk.sh misaligned)
elf=build/ge-wii.elf; [ "$1" = -m ] && { elf=build/misaligned/ge-wii.elf; shift; }
cd "$(dirname "$0")/../.." && here=$(pwd -W 2>/dev/null || pwd)
MSYS_NO_PATHCONV=1 docker run --rm --network none -v "$here:/work:ro" -w /work/ge-wii devkitpro/devkitppc:latest \
    /opt/devkitpro/devkitPPC/bin/powerpc-eabi-addr2line -a -f -i -s -e $elf "$@"
