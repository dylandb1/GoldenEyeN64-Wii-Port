#!/bin/bash
# Trial link: which symbols does the game use that are not built anywhere yet?
P=/opt/devkitpro/devkitPPC/bin/powerpc-eabi-
cd "${1:-build}"; objs="$(find src -name '*.o') rom/rom_symbols.o"
${P}nm -g --defined-only $objs | awk 'NF==3{print $3, $2}' | sort > /tmp/def
cut -d' ' -f1 /tmp/def | sort -u > /tmp/defn; ${P}nm -u $objs | awk '$1=="U"{print $2}' | sort -u > /tmp/undef
comm -23 /tmp/undef /tmp/defn > missing.txt
awk '$2 ~ /[TDRBSG]/{print $1}' /tmp/def | sort | uniq -d > double.txt
echo "defined $(wc -l < /tmp/defn), missing $(wc -l < missing.txt), double $(wc -l < double.txt)"
${P}size -t $objs | tail -1
