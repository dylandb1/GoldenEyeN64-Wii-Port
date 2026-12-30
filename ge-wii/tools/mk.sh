#!/bin/bash
# Builds and shows only what matters. Usage: tools/mk.sh [all | coop | misaligned | coop-misaligned | types | padtest] [lines]
#   coop        ge-wii-coop.dol, the co-op game
#   misaligned  build/misaligned/ge-wii.elf, which crashes on purpose at every misaligned access
#   types       see tools/types.sh
goal=(${1:-all})
[ "$1" = misaligned ] && goal=(MISALIGNED=1 BUILD=build/misaligned build/misaligned/ge-wii.elf)
[ "$1" = coop ] && goal=(COOP=1 BUILD=build/coop ge-wii-coop.dol)
[ "$1" = coop-misaligned ] && goal=(COOP=1 MISALIGNED=1 BUILD=build/coop-misaligned build/coop-misaligned/ge-wii.elf)
[ "$1" = types ] && goal=(TYPES=1 BUILD=build/types build/types/ge-wii.elf)
cd "$(dirname "$0")/../.." && mkdir -p ge-wii/build
sh ./build.sh ge-wii -k -j12 "${goal[@]}" > ge-wii/build/mk.log 2>&1
result=$?
grep -v 'eabi-gcc' ge-wii/build/mk.log | grep -E 'error|FAILED|warning|all good|Assert' | cut -c1-190 | head -${2:-40}
grep -oE 'undefined reference to .*|multiple definition of [^;]*' ge-wii/build/mk.log | sort | uniq -c
[ $result = 0 ] && echo "built: ${1:-all}" || echo "build failed, see ge-wii/build/mk.log"
exit $result
