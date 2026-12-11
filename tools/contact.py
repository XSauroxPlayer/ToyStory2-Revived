"""Contact sheet of the frames a test saved (game/shots/*.bmp) -> scratch/test/sheet.png
Usage: python tools/contact.py [columns=4] [thumb width=480]"""
import sys
from pathlib import Path
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parent.parent
cols = int(sys.argv[1]) if len(sys.argv) > 1 else 4
tw = int(sys.argv[2]) if len(sys.argv) > 2 else 480
files = sorted((ROOT / "game" / "shots").glob("*.bmp"))
thumbs = []
for f in files:
    im = Image.open(f).convert("RGB")
    im = im.resize((tw, max(1, im.height * tw // im.width)))
    ImageDraw.Draw(im).text((4, 4), f.stem, fill=(255, 0, 255))
    thumbs.append(im)
if not thumbs:
    sys.exit("no shots")
th = max(t.height for t in thumbs)
rows = (len(thumbs) + cols - 1) // cols
sheet = Image.new("RGB", (cols * tw, rows * th))
for i, t in enumerate(thumbs):
    sheet.paste(t, ((i % cols) * tw, (i // cols) * th))
out = ROOT / "scratch" / "test" / "sheet.png"
sheet.save(out)
print(out, len(thumbs), "frames", Image.open(files[0]).size)
