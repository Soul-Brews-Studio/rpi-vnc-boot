"""largeserver.py 4k | broken WxH: a VNC server that sends a screen of this size the way a Mac does: in one large piece (ZRLE), here over
a network that is not fast. "broken" hangs up in the middle of its first picture, every time. There is grain in the picture like in a
photo, so that it does not compress well. /pi/sent.png is the picture as the Pi's monitor should show it."""
import random, socket, struct, subprocess, sys, threading, time, zlib
from PIL import Image, ImageChops

W, H = map(int, sys.argv[2].split("x"))
monitor = tuple(map(int, open("/pi/monitor").read().split("x")))
subprocess.run(["/usr/bin/python3", "-I", "/lab/tools/testcard.py", sys.argv[1].upper(), f"{W}x{H}", "/pi/sent.png"], check=True)
grain = Image.frombytes("RGB", (W // 3, H // 3), bytes(b & 1 for b in random.Random(1).randbytes(W // 3 * (H // 3) * 3))).resize((W, H), Image.NEAREST)
large = ImageChops.add(Image.open("/pi/sent.png").convert("RGB"), grain.point(lambda v: v * 8))
fits = (monitor[0], H * monitor[0] // W) if W * monitor[1] > H * monitor[0] else (W * monitor[1] // H, monitor[1])
shown = Image.new("RGB", monitor)
shown.paste(large.resize(fits, Image.BILINEAR), ((monitor[0] - fits[0]) // 2, (monitor[1] - fits[1]) // 2))
shown.save("/pi/sent.png")
squeeze, tiles = zlib.compressobj(1), []
for y in range(0, H, 64):
    for x in range(0, W, 64):
        tile = large.crop((x, y, min(x + 64, W), min(y + 64, H)))
        tiles.append(squeeze.compress(b"\0" + tile.tobytes("raw", "BGR")))
data = b"".join(tiles) + squeeze.flush(zlib.Z_SYNC_FLUSH)
rectangle = lambda x, y, w, h, encoding: struct.pack(">BxHHHHHi", 0, 1, x, y, w, h, encoding)
first = rectangle(0, 0, W, H, 16) + struct.pack(">I", len(data)) + data


def serve(s):
    f = s.makefile("rb")
    s.sendall(b"RFB 003.008\n")
    f.read(12)
    s.sendall(b"\1\1")                                          # one way in: without a password
    f.read(1)
    s.sendall(b"\0\0\0\0")
    f.read(1)
    s.sendall(struct.pack(">HHBBBBHHHBBBxxxI", W, H, 32, 24, 0, 1, 255, 255, 255, 16, 8, 0, 12) + b"Large screen")
    sent = False
    while kind := f.read(1):
        if kind[0] == 2:
            f.read(4 * struct.unpack(">xH", f.read(3))[0])
        elif kind[0] == 3:
            only_changes, x, y, w, h = struct.unpack(">BHHHH", f.read(9))
            if not sent:
                sent = True
                end = len(first) // 2 if sys.argv[1] == "broken" else len(first)
                for i in range(0, end, 1400):
                    s.sendall(first[i:min(i + 1400, end)])
                    time.sleep(0.001)
                if end < len(first):
                    break
            elif not only_changes:                              # the viewer asks for a pixel to see if we are still here
                s.sendall(rectangle(x, y, w, h, 0) + large.crop((x, y, x + w, y + h)).tobytes("raw", "BGRX"))
        else:
            f.read({0: 19, 4: 7, 5: 5}[kind[0]])
    s.shutdown(socket.SHUT_RDWR)


listen = socket.create_server(("10.0.2.2", 5900))
print(f"ready, {len(first)} bytes", flush=True)
while True:
    s, _ = listen.accept()
    s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    threading.Thread(target=serve, args=(s,), daemon=True).start()
