"""The played Pi and a small VNC server, for try.py"""
import os, pathlib, random, socket, struct, subprocess, sys, threading, time
from PIL import Image

EV_SYN, EV_KEY, EV_REL, EV_ABS = 0, 1, 2, 3
LEFT, RIGHT = 0x110, 0x111
CTRL, ALT, SHIFT, KEY_S, KEY_D, KEY_A, TAB, ENTER, ESC = 29, 56, 42, 31, 32, 30, 15, 28, 1
failed = []


def check(good, what, more=""):
    if not good: failed.append(what)
    print(f"{'ok    ' if good else 'FAILED'} {what}" + ("" if good else f": {str(more)[-1500:]}"), flush=True)
    return good


def wait(found, seconds=8):
    end = time.time() + seconds
    while time.time() < end:
        if r := found():
            return r
        time.sleep(0.02)
    return found()


class Server(threading.Thread):                                # just enough of VNC. It writes down keys and pointer
    def __init__(self, w=640, h=400, host="127.0.0.1", port=5900, name="Fake", seed=7, slow=0, pieces=1):
        super().__init__(daemon=True)
        self.w, self.h, self.name_, self.slow, self.seed, self.pieces = w, h, name, slow, seed, pieces
        self.heard, self.logins, self.asked, self.frozen, self.kind = [], 0, 0, False, 1
        self.paint()
        self.listen = socket.create_server((host, port), reuse_port=True)
        self.line, self.lock, self.took = None, threading.Lock(), None
        self.start()

    def paint(self):
        noise = random.Random(self.seed).randbytes(self.w * 4)
        rows = [bytes(b ^ (y * 5 & 255) if i % 4 < 3 else 0 for i, b in enumerate(noise)) for y in range(256)]
        self.pixels = bytearray(b"".join(rows[y & 255] for y in range(self.h)))

    def run(self):
        while True:
            try:
                line, _ = self.listen.accept()
            except OSError:
                return
            threading.Thread(target=self.client, args=(line,), daemon=True).start()

    def client(self, line):
        self.line, self.began, self.took = line, time.time(), None
        try:
            self.talk(line)
        except (OSError, EOFError):
            pass

    def rect(self, x, y, w, h):
        data = b"".join(self.pixels[((y + i) * self.w + x) * 4:((y + i) * self.w + x + w) * 4] for i in range(h))
        return struct.pack(">HHHHi", x, y, w, h, 0) + data

    def update(self, x, y, w, h, color):                       # these pixels are new, and the viewer gets them
        for i in range(y, y + h): self.pixels[(i * self.w + x) * 4:(i * self.w + x + w) * 4] = bytes((color & 255, color >> 8 & 255, color >> 16, 0)) * w
        with self.lock: self.line.sendall(struct.pack(">BxH", 0, 1) + self.rect(x, y, w, h))

    def few_colors(self, x, y, colors):                        # 4x2 pixels as "Tight" sends them: the four colours, and which one is where
        at = [0, 1, 2, 3, 3, 2, 1, 0]
        for i, c in enumerate(at): self.pixels[((y + i // 4) * self.w + x + i % 4) * 4:((y + i // 4) * self.w + x + i % 4 + 1) * 4] = bytes((*reversed(colors[c]), 0))
        with self.lock: self.line.sendall(struct.pack(">BxH", 0, 1) + struct.pack(">HHHHi", x, y, 4, 2, 7) + bytes((0x40, 1, 3)) + bytes(sum(colors, ())) + bytes(at))

    def resize(self, w, h):
        with self.lock:                                        # nobody gets a picture of the new size who does not know it yet
            self.w, self.h = w, h
            self.paint()
            self.line.sendall(struct.pack(">BxH", 0, 1) + struct.pack(">HHHHi", 0, 0, w, h, -223))

    def talk(self, s):
        def get(n):
            data = b""
            while len(data) < n:
                if not (more := s.recv(n - len(data))): raise EOFError
                data += more
            return data
        s.sendall(b"RFB 003.008\n"); get(12); s.sendall(bytes((1, self.kind))); get(1)
        if self.kind == 2:                                     # with a password, and any is right
            s.sendall(bytes(16)); get(16)
        time.sleep(self.slow)
        s.sendall(bytes(4)); get(1)
        s.sendall(struct.pack(">HH", self.w, self.h) + struct.pack(">BBBBHHHBBB3x", 32, 24, 0, 1, 255, 255, 255, 16, 8, 0) + struct.pack(">I", len(self.name_)) + self.name_.encode())
        self.logins += 1
        size = None
        while True:
            kind = get(1)[0]
            while self.frozen: time.sleep(0.05)
            if kind == 0: get(19)
            elif kind == 2: get(1), get(4 * struct.unpack(">H", get(2))[0])
            elif kind == 3:
                changes, x, y, w, h = struct.unpack(">BHHHH", get(9))
                self.asked += 1
                if changes and size and (w, h) != (1, 1) and not self.took: self.took = time.time() - self.began   # it has the first picture
                with self.lock:
                    if not changes or size != (self.w, self.h):
                        if (w, h) != (1, 1): x, y, w, h, size = 0, 0, self.w, self.h, (self.w, self.h)
                        n = min(self.pieces, h); at = [y + h * i // n for i in range(n + 1)]
                        s.sendall(struct.pack(">BxH", 0, n) + b"".join(self.rect(x, a, w, b - a) for a, b in zip(at, at[1:])))
            elif kind == 4:
                down, key = struct.unpack(">BxxI", get(7))
                self.heard.append((key, bool(down)))
            elif kind == 5:
                buttons, x, y = struct.unpack(">BHH", get(5))
                self.heard.append((buttons, x, y))

    def hang_up(self): self.line.shutdown(socket.SHUT_RDWR)

    def stop(self):
        self.listen.shutdown(socket.SHUT_RDWR)
        self.listen.close()
        if self.line:
            try: self.line.shutdown(socket.SHUT_RDWR)
            except OSError: pass


class Pi:
    def __init__(self, card="server = 127.0.0.1\n", monitor="1280x720x32 16", net="1 1 0 1 127.0.0.1", servers="", wifi="", slow="", program="/work/test/" + sys.argv[1]):
        os.makedirs("/dev/input", exist_ok=True); os.makedirs("/t", exist_ok=True); os.makedirs("/run/vnc-boot", exist_ok=True)
        for f in pathlib.Path("/dev/input").iterdir(): f.unlink()
        pathlib.Path("/t/vnc.txt").write_text(card)
        self.servers(servers); self.net(net); self.wifi(wifi); self.slow(slow)
        self.lines, self.at = {}, (0, 0)
        self.monitor(monitor)
        self.log_file = open("/t/log", "w+")
        env = {"PATH": os.environ["PATH"], "HOME": "/tmp", "ASAN_OPTIONS": "detect_stack_use_after_return=0:detect_leaks=0:allocator_may_return_null=1", "UBSAN_OPTIONS": "print_stacktrace=1",
               "TSAN_OPTIONS": "suppressions=/lab/test/played/threads.txt:history_size=4:second_deadlock_stack=1"}
        self.process = subprocess.Popen([program, "start", "/t/vnc.txt"], stdout=self.log_file, stderr=self.log_file, stdin=subprocess.DEVNULL, env=env)
        self.began = time.time()

    def file(self, name, words):
        pathlib.Path(name + ".new").write_text(words)
        os.rename(name + ".new", name)

    def monitor(self, how):
        if how: self.w, self.h, self.bits = map(int, how.split()[0].split("x"))
        if how: self.row = self.w * self.bits // 8 + 64
        if how and not os.path.exists("/dev/fb0"): pathlib.Path("/dev/fb0").write_bytes(bytes(3840 * 2160 * 4 + 64 * 2160))
        self.file("/t/monitor", how)

    def net(self, how): self.file("/t/net", how)
    def wifi(self, how): self.file("/run/vnc-boot/wifi", how)
    def servers(self, how): self.file("/t/servers", how)
    def slow(self, how): self.file("/t/slow", how)
    def log(self): return pathlib.Path("/t/log").read_text(errors="replace")

    def says(self, what, seconds=8, before=0):
        return check(wait(lambda: self.log().count(what) > before, seconds), f"   the log says \"{what[:90]}\"", self.log())

    def plug(self, n):
        name = f"/dev/input/event{n}"
        os.mkfifo(name)
        self.lines[n] = os.open(name, os.O_RDWR)
        word = ["input: Keys", "input: Tablet", "input: Mouse"][n]
        before = self.log().count(word)
        return wait(lambda: self.log().count(word) > before)

    def unplug(self, n):
        os.unlink(f"/dev/input/event{n}")
        os.close(self.lines.pop(n))

    def send(self, n, *events):
        os.write(self.lines[n], b"".join(struct.pack("qqHHi", 0, 0, *e) for e in (*events, (EV_SYN, 0, 0))))

    def keys(self, *codes):
        for c in codes: self.send(0, (EV_KEY, c, 1))
        for c in reversed(codes): self.send(0, (EV_KEY, c, 0))
        time.sleep(0.03)

    def point(self, x, y, *more):
        self.at = x, y
        self.send(1, (EV_ABS, 0, (x * 32767 + self.w // 2) // (self.w - 1)), (EV_ABS, 1, (y * 32767 + self.h // 2) // (self.h - 1)), *more)
        time.sleep(0.02)

    def click(self, x, y):
        self.point(x, y); self.point(x, y, (EV_KEY, LEFT, 1)); self.point(x, y, (EV_KEY, LEFT, 0))

    def drag(self, x, y, to_x, to_y, steps=12):
        self.point(x, y); self.point(x, y, (EV_KEY, LEFT, 1))
        for i in range(1, steps + 1): self.point(x + (to_x - x) * i // steps, y + (to_y - y) * i // steps)
        self.point(to_x, to_y, (EV_KEY, LEFT, 0))

    def picture(self):
        with open("/dev/fb0", "rb") as f: data = f.read(self.row * self.h)
        return Image.frombuffer("RGB", (self.w, self.h), data, "raw", "BGRX" if self.bits == 32 else "BGR;16", self.row, 1)

    def save(self, name): self.picture().save(f"/pictures/{name}-{sys.argv[1]}.png")

    def window(self, x, y):                                    # its red button is there
        r, g, b = self.picture().getpixel((x, y))
        return r > 220 and 60 < g < 120 and 60 < b < 120

    def shows(self, server):                                   # every pixel of the remote screen, 1:1
        p = self.picture().tobytes("raw", "BGRX")
        left, top = (self.w - server.w) // 2, (self.h - server.h) // 2
        want = server.pixels
        for y in range(server.h):
            at = ((top + y) * self.w + left) * 4
            row, is_ = want[y * server.w * 4:(y + 1) * server.w * 4], p[at:at + server.w * 4]
            if any(row[i::4] != is_[i::4] for i in range(3)): return False
        return True

    def off(self):
        gone = self.process.poll()
        self.process.terminate()
        self.process.wait()
        text = self.log()
        check(gone is None, "   it still ran", f"{gone} {text}")
        check("Sanitizer" not in text and "runtime error" not in text, "   nothing found by the sanitizer", text)
        for n in list(self.lines): self.unplug(n)
