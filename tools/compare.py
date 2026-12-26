"""compare.py SHOWN.png [SENT.png [N]]: how many pixels of the Pi's screen differ from SENT.png, or without it from what the VNC
server's screen has right now. Ends with 0 if none does. N: up to N of 255 do not count (two programs that scale round differently).
A mouse pointer on the server's screen counts as a difference: the server draws it only into what it sends."""
import sys
from PIL import Image, ImageChops, ImageGrab

shown = Image.open(sys.argv[1]).convert("RGB")
there = (Image.open(sys.argv[2]) if sys.argv[2:] else ImageGrab.grab(xdisplay=":0")).convert("RGB")
if there.size != shown.size:
    there = there.resize(shown.size, Image.BILINEAR)
    print("sizes differ; compared with the server's screen in the size of the Pi's")
red, green, blue = ImageChops.difference(there, shown).split()
diff = ImageChops.lighter(ImageChops.lighter(red, green), blue)      # the largest difference of the three, never rounded away
allowed = int(sys.argv[3]) if sys.argv[3:] else 0
wrong = sum(diff.histogram()[allowed + 1:])
total = shown.width * shown.height
print(f"{wrong} of {total} pixels differ" + (f" by more than {allowed} of 255" if allowed else "") + (f", the most by {diff.getextrema()[1]} of 255, in the area {diff.getbbox()}" if wrong else ""))
sys.exit(wrong > 0)
