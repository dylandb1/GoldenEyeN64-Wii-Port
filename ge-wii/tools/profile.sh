#!/bin/bash
# Shows which functions take the time. Usage: tools/profile.sh build/levels/level29.log [number]
# The test script must have a line "profile <frame>".
cd "$(dirname "$0")/.." && here="$(cd .. && (pwd -W 2>/dev/null || pwd))"
[ build/symbols.txt -nt build/ge-wii.elf ] || MSYS_NO_PATHCONV=1 docker run --rm --network none -v "$here:/work" -w /work/ge-wii \
    devkitpro/devkitppc:latest /opt/devkitpro/devkitPPC/bin/powerpc-eabi-nm -n build/ge-wii.elf > build/symbols.txt
python3 -I - "$1" "${2:-40}" <<'P'
import sys, re, bisect, collections
syms = [(int(l[:8], 16), l.split()[2]) for l in open('build/symbols.txt') if len(l.split()) == 3 and l.split()[1] in 'tT']
adr = [a for a, _ in syms]
c = collections.Counter(); n = 0
for l in open(sys.argv[1], errors='ignore'):
    m = re.search(r'profile ((?:[0-9a-f]{8} ?){8})', l)
    if m:
        for x in m[1].split():
            i = bisect.bisect_right(adr, int(x, 16)) - 1
            c[syms[i][1] if i >= 0 else '?'] += 1; n += 1
print(n, 'samples')
for name, k in c.most_common(int(sys.argv[2])): print(f'{100*k/n:5.1f}%  {name}')
P
