#!/usr/bin/env python3
"""Looks for game content in files before they are published: check-clean.py <rom> $(git ls-files)

Checks whether rows of numbers (at least 24 bytes, not monotonous) are also in the ROM, plain or packed.
"""
import re, struct, sys, zlib

rom = open(sys.argv[1], "rb").read()
parts = [rom]
for m in re.finditer(b"\x11\x72", rom):
    try:
        d = zlib.decompressobj(-15)
        out = d.decompress(rom[m.start() + 2:m.start() + 2 + 0x80000])
        if d.eof and len(out) > 64:
            parts.append(out)
    except zlib.error:
        pass
data = b"\0" * 32 + (b"\0" * 32).join(parts)
print(f"{len(parts) - 1} packed pieces, {len(data)} bytes to search")
NUMBER = re.compile(r"(?<![\w.])-?(?:0[xX][0-9a-fA-F]+|\d+\.\d*(?:[eE][-+]?\d+)?|\d+)")


def wrap(x, size):
    if not -(256 ** size) // 2 <= x < 256 ** size:
        raise OverflowError
    return int(x) & (256 ** size - 1)


found = 0
for name in sys.argv[2:]:
    raw = open(name, "rb").read()
    if raw[:4] == b"\x89PNG":
        continue
    text = re.sub(r"\((?:u?int\d+_t|[su]\d+|f32)\)", "", raw.decode("utf8", "ignore"))
    for block in re.findall(r"\{[^;]*\}", text):
        floats = [float(x) if "x" not in x.lower() else float(int(x, 16)) for x in NUMBER.findall(block)]
        for code, size in (("B", 1), ("H", 2), ("I", 4), ("f", 4)):
            n = 24 // size
            for i in range(0, len(floats) - n + 1):
                try:
                    v = floats[i:i + n]
                    key = struct.pack(f">{n}{code}", *(v if code == "f" else [wrap(x, size) for x in v]))
                except (OverflowError, struct.error):
                    continue
                steps = {b - a for a, b in zip(v, v[1:])}
                if len(set(v)) >= 5 and len(steps) > 1 and key in data:
                    print(f"{name}: {code}-row from {v[:6]}"); found += 1
                    break
print("game content found" if found else "no game content found")
sys.exit(found > 0)
