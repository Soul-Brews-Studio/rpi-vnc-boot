"""looks.py SECONDS: starts with the Pi, looks at its monitor ten times a second until the picture of the server is there, and says what was on it.
Whatever is neither black or white from edge to edge, nor the kitten, nor the desktop, nor that picture goes to /pi/other-N.png. Ends with 0
if nothing did, and if it was never black again after the first kitten. A look may meet the moment in which one of these pictures takes the
place of another: then each pixel is from one of them, or white, as Linux wipes the screen before it draws. Where something moves (MOVES) it
may be another, as the picture has gone on since the last look."""
import sys, time
sys.path.insert(0, "/lab/tools")
from PIL import Image, ImageChops
from qemu import Qemu

# On a monitor of 1280x720: the bar under the kitten; in the window its bar and the time; the dock; the clock in the menu bar
MOVES = (530, 570, 750, 584), (76, 390, 616, 430), (470, 580, 810, 720), (1000, 0, 1280, 30)
sent = Image.open("/pi/sent.png").convert("RGB").tobytes()
pi = Qemu("/pi/qmp.sock", 60)                                   # it starts at the same time
start = time.monotonic()


def what(i):
    w, h = i.size
    if i.tobytes() == sent: return "the picture of the server"
    if not any(high for _, high in i.getextrema()): return "black"
    if all(low == 255 for low, _ in i.getextrema()): return "white"
    if i.getpixel((5, 5)) == i.getpixel((w - 10, h - 20)) == i.getpixel((5, h - 1)) == (255, 255, 255): return "the kitten"
    if i.getpixel((98, 137)) == (255, 95, 87): return "the desktop"      # the red button of its window
    return "something else"


def differs(a, b):                                              # 0 where a pixel is the same, or something moves
    red, green, blue = ImageChops.difference(a, b).split()
    new = ImageChops.lighter(ImageChops.lighter(red, green), blue)
    for area in MOVES: new.paste(0, area)
    return new


def between(i, last, after):                                    # is each pixel of i from one of the two, or white?
    if after.size != i.size: return False
    if last.size != i.size: last = Image.new("RGB", i.size)
    new = differs(i, after)
    white = differs(i, Image.new("RGB", i.size, "white"))
    if not ImageChops.darker(ImageChops.darker(differs(i, last), new), white).getbbox(): return True
    area = new.getbbox()                                        # or the upper rows are the next one's, and from there on it is what we never saw whole
    return area[1] > 0 and area[3] == i.height and after.getextrema() != ((0, 0),) * 3


seen, odd, others, last = [], [], 0, None                       # odd: looks that may be half of the last and half of the next picture
while (not seen or seen[-1][0] != "the picture of the server") and time.monotonic() - start < float(sys.argv[1]):
    pi.picture(filename="look.ppm")
    now, image = time.monotonic() - start, Image.open("/pi/look.ppm").convert("RGB")
    name = what(image)
    if name == "something else":
        odd.append(image)
    else:
        for i in odd:
            if last and between(i, last, image): continue
            others += 1
            i.save(f"/pi/other-{others}.png")
        odd, last = [], image
        if not seen or seen[-1][0] != name: seen.append([name, now, 0])
        seen[-1][2] += 1
    time.sleep(0.07)
print(f"{sum(n for _, _, n in seen)} looks at the monitor: " + ", ".join(f"{name} from {at:.1f} s on" for name, at, _ in seen)
      + (f"; {others + len(odd)} looks at something else" if others or odd else "; never anything else"))
names = [name for name, _, _ in seen]
flickers = "the kitten" in names and "black" in names[names.index("the kitten"):]
sys.exit(bool(others or odd or not seen or names[-1] != "the picture of the server" or flickers))
