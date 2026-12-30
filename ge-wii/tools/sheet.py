"""Puts the first 36 frames of a test on one sheet, numbered: sheet.py <folder> <out.png>"""
import glob, re, sys
from PIL import Image, ImageDraw

folder, out = sys.argv[1:]
files = sorted(glob.glob(folder + '/framedump_*.png'), key=lambda p: int(re.findall(r'_(\d+)\.', p)[-1]))
sheet = Image.new('RGB', (6 * 322, 6 * 200))
draw = ImageDraw.Draw(sheet)
n = 0
for f in files[1:37]:
    try:
        im = Image.open(f).convert('RGB').resize((320, 198))
    except Exception:
        continue
    x, y = n % 6 * 322, n // 6 * 200
    sheet.paste(im, (x, y))
    draw.text((x + 3, y + 3), str(n), fill='yellow')
    n += 1
sheet.save(out)
