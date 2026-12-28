"""try.py PROGRAM PART: the whole viewer with played hardware (fake.c, pi.py), in a container without a network. ./build test runs all parts"""
import re, signal, sys
sys.path.insert(0, "/lab/test/played")
from pi import *

SHOW_IT, LOOK_AGAIN, FIRST = (281, 296), (145, 296), 363       # buttons and the first server, when two lines of words are above them. Next one: 34 lower


def there(p): return p.window(98, 137)                         # the desktop, with the first window at its place


def to_desktop(p):
    p.keys(CTRL, ALT, KEY_D)
    return check(wait(lambda: there(p)), "Ctrl+Alt+D: the desktop", p.log())


def remote():                                                  # the picture comes by itself, and the desktop on demand
    s, p = Server(1280, 720), Pi()
    check(wait(lambda: p.log().count("PICTURE") and p.shows(s)), "the remote screen comes by itself, every pixel", p.log())
    check(p.plug(0) and p.plug(1) and p.plug(2), "keyboard, tablet, mouse")
    s.heard.clear(); p.keys(KEY_A)
    check(wait(lambda: s.heard == [(0x61, True), (0x61, False)]), "a key", s.heard)
    s.heard.clear(); p.click(640, 360)
    check(wait(lambda: s.heard == [(0, 640, 360), (1, 640, 360), (0, 640, 360)]), "a click", s.heard)
    s.update(100, 100, 50, 60, 0x123456); check(wait(lambda: p.shows(s)), "new pixels")
    p.keys(CTRL, ALT, KEY_S); check(wait(lambda: not p.shows(s)), "Ctrl+Alt+S: the panel is there")
    time.sleep(1.2); s.update(1000, 20, 270, 130, 0xffffff); time.sleep(0.3); p.save("panel")
    p.keys(CTRL, ALT, KEY_S); check(wait(lambda: p.shows(s)), "the panel is gone, and nothing of it stays")
    s.heard.clear()
    p.send(0, (EV_KEY, SHIFT, 1)); p.send(0, (EV_KEY, KEY_A, 1)); p.point(500, 300, (EV_KEY, LEFT, 1)); time.sleep(0.1)
    to_desktop(p)
    down = dict(e for e in s.heard if len(e) == 2)
    check(not any(down.values()) and [e for e in s.heard if len(e) == 3][-1][0] == 0, "   nothing stays pressed on the other computer", s.heard)
    s.heard.clear()
    p.send(0, (EV_KEY, KEY_A, 0)); p.send(0, (EV_KEY, SHIFT, 0)); p.point(500, 300, (EV_KEY, LEFT, 0)); p.keys(KEY_A); p.click(700, 500); time.sleep(0.3)
    check(not s.heard, "   and it hears nothing of what somebody does here", s.heard)
    s.update(5, 5, 20, 20, 0xabcdef); time.sleep(0.2)
    n = p.log().count("PICTURE"); p.click(*SHOW_IT)
    check(wait(lambda: p.shows(s)) and p.log().count("PICTURE") == n + 1, "Show it: the remote screen at once, with what is new", p.log())
    check(wait(lambda: s.heard and s.heard[-1] == (0, *p.at)), "   and its pointer comes to the hand", s.heard)
    check(s.logins == 1, "   all that on one connection")
    n = p.log().count("PICTURE"); s.hang_up()
    check(wait(lambda: s.logins == 2 and p.log().count("PICTURE") == n + 1 and p.shows(s)), "the server hangs up: it comes back by itself", p.log())
    for w, h in (800, 600), (1920, 1080), (1279, 719), (1280, 720):
        n = p.log().count("PICTURE"); s.resize(w, h)
        check(wait(lambda: p.log().count("PICTURE") == n + 1 and f"{w}x{h} shown as" in p.log().split("PICTURE")[-1]), f"its screen has {w}x{h} pixels now", p.log())
    check(wait(lambda: p.shows(s)), "   and every pixel is right")
    p.net("1 1 0 0 -"); p.says("the network cable is out"); check(wait(lambda: there(p)), "cable out: the desktop says so")
    p.net("1 1 0 1 127.0.0.1"); check(wait(lambda: s.logins == 3 and p.shows(s)), "cable in: the picture again", p.log())
    p.off()


def desktop():                                                 # desktop = yes, and a list of servers
    s, t = Server(1280, 720, name="one"), Server(800, 600, "127.0.0.2", 5901, name="two", seed=9)
    Server(640, 480, "127.0.0.3", 5902, name="slow", seed=3, slow=6)
    p = Pi(card="server = 127.0.0.1\ndesktop = yes\n", servers="5901 127.0.0.2 Second\n5902 127.0.0.3 Slow one\n5999 127.0.0.4 Nobody\n")
    p.plug(0); p.plug(1)
    p.says("is ready"); p.says("Its picture is ready"); time.sleep(2)
    check(there(p) and not p.log().count("PICTURE"), "desktop = yes: it stays until somebody asks for the picture", p.log())
    p.save("desktop"); s.heard.clear()
    p.click(300, FIRST); p.says('PICTURE on the screen: Second (127.0.0.2:5901), "two", 800x600')
    check(s.logins == 1 and not s.heard, "   a click on another server: the first one hears nothing of it", s.heard)
    to_desktop(p); time.sleep(0.5); p.save("second")
    p.click(300, FIRST + 34); time.sleep(1); p.says("Waiting for the remote screen: Slow one"); p.save("slow")
    n = p.log().count('PICTURE on the screen: Second (127.0.0.2:5901), "two"')
    p.click(300, FIRST); check(wait(lambda: p.log().count('PICTURE on the screen: Second (127.0.0.2:5901), "two"') == n + 1, 4),
                               "   it takes long, and somebody clicks on the other one: that one at once", p.log())
    to_desktop(p); p.click(300, FIRST + 68); p.says("no VNC server runs on it"); time.sleep(3)
    check(there(p), "   nobody is there: it says why, and stays with that"); p.save("nobody")
    p.click(300, FIRST + 102); p.says('PICTURE on the screen: 127.0.0.1:5900, "one"')
    last = [w.split("on the screen: ")[1] for w in p.log().splitlines() if "on the screen: Waiting for the remote" in w][-1]
    check(last == "Waiting for the remote screen: 127.0.0.1:5900 Connecting", "   back to the one in vnc.txt, and no other name on the way", p.log())
    to_desktop(p); n, m = p.log().count("PICTURE"), p.log().count("ended after")
    s.hang_up(); check(wait(lambda: p.log().count("ended after") == m + 1 and s.logins == 3), "the server hangs up: connected again"); time.sleep(1)
    check(p.log().count("PICTURE") == n and there(p), "   and the desktop stays", p.log())
    p.servers("5901 127.0.0.2 Second\n"); p.click(*LOOK_AGAIN); time.sleep(2.2); p.save("less")
    p.drag(300, 137, 700, 400); time.sleep(0.2); check(p.window(498, 400), "a window goes where somebody drags it"); p.save("drag")
    p.keys(TAB); p.keys(ENTER); p.unplug(1); time.sleep(1.5); check(p.process.poll() is None, "the mouse is unplugged")
    p.off()


def hangs():                                                   # the desktop does not stand still, whatever the server does
    s = Server(1280, 720); p = Pi(card="server = 127.0.0.1\ndesktop = yes\n")
    p.plug(0); p.plug(1); p.says("is ready"); time.sleep(0.5)

    def slowest():                                             # from the hand to the monitor
        worst = 0
        for i in range(60):
            x, y = 900 + i * 4, 200 + i
            before = p.picture().getpixel((x + 2, y + 5)); began = time.time()
            p.send(1, (EV_ABS, 0, (x * 32767 + 640) // 1279), (EV_ABS, 1, (y * 32767 + 360) // 719))
            wait(lambda: p.picture().getpixel((x + 2, y + 5)) != before or time.time() - began > 1.5, 2)
            worst = max(worst, time.time() - began)
        return worst
    quiet = slowest(); s.frozen = True; time.sleep(3.5); frozen = slowest()
    check(frozen < quiet + 0.4, f"the pointer follows the hand in {quiet * 1000:.0f} ms, and in {frozen * 1000:.0f} ms when the server hangs", frozen)
    p.says("the server stopped answering", 15)
    s.frozen = False; p.says("the picture of", 10, 1); p.off()


def slow():                                                    # a small processor needs seconds to draw the desktop
    s = Server(1280, 720, pieces=40); p = Pi(net="1 1 0 0 -", slow="2"); p.says("No network cable", 30); p.net("1 1 0 1 127.0.0.1")
    wait(lambda: s.took, 60); check(s.took and s.took < 3, f"where that takes 2 s, the connection does not wait for it: log-in and picture in {s.took or 99:.1f} s", p.log())
    p.says("PICTURE", 20); p.off()
    p = Pi(card="server = 127.0.0.1\ndesktop = yes\n", slow="7"); p.says("connected to", 60); time.sleep(32)
    check(s.logins == 2 and "ended after" not in p.log(), "where that takes 7 s, a server that has nothing to say is not taken for a dead one", p.log()); p.off()


def encrypted():                                               # a real server with TLS. Two threads send there, and a third party holds a lock
    open("/tmp/pass", "wb").write(subprocess.run(["vncpasswd", "-f"], input=b"secret12\n", capture_output=True).stdout); os.chmod("/tmp/pass", 0o600)
    x = subprocess.Popen(["Xtigervnc", ":1", "-geometry", "1280x720", "-depth", "24", "-SecurityTypes", "TLSVnc", "-rfbauth", "/tmp/pass", "-rfbport", "5900", "-ac"],
                         stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    time.sleep(1); env = dict(os.environ, DISPLAY=":1")
    p = Pi(card="server = 127.0.0.1\npassword = secret12\n"); p.says("PICTURE", 15); p.plug(0); p.plug(1)

    def pointer():                                             # where it is on the server
        said = subprocess.run(["xinput", "query-state", "TigerVNC pointer"], env=env, capture_output=True, text=True).stdout
        return tuple(int(v) for v in re.findall(r"valuator\[[01]\]=(-?\d+)", said)[:2])

    def slowest():                                             # from the hand to the other computer
        worst = 0
        for i in range(40):
            x_, y_ = 100 + i * 7, 100 + i * 3; began = time.time()
            p.send(1, (EV_ABS, 0, (x_ * 32767 + 640) // 1279), (EV_ABS, 1, (y_ * 32767 + 360) // 719))
            wait(lambda: pointer() == (x_, y_), 3); worst = max(worst, time.time() - began)
        return worst
    time.sleep(2); quiet = slowest()
    storm = subprocess.Popen(["python3", "-c", "import subprocess, time, random\nwhile True: subprocess.run(['xsetroot', '-solid', '#%06x' % random.randrange(1 << 24)]); time.sleep(0.02)"], env=env)
    time.sleep(1); busy = slowest()
    check(quiet < 0.5 and busy < 1, f"keys and pointer do not wait: {quiet * 1000:.0f} ms while nothing comes, {busy * 1000:.0f} ms while much comes", (quiet, busy))
    for i in range(40):                                        # faster than anybody can look
        p.keys(CTRL, ALT, KEY_D); time.sleep(random.random() / 8); p.click(*SHOW_IT); time.sleep(random.random() / 8)
        if i % 5 == 0: p.keys(CTRL, ALT, KEY_S)
    if p.log().rfind("back to the desktop") < p.log().rfind("PICTURE"): p.keys(CTRL, ALT, KEY_D)
    n, good = p.log().count("PICTURE"), 0
    for i in range(20):                                        # and each time all of it is there
        good += bool(wait(lambda: there(p), 3)); p.click(*SHOW_IT)
        good += bool(wait(lambda: p.log().count("PICTURE") == n + i + 1 and not there(p), 3)); p.keys(CTRL, ALT, KEY_D)
    check(good == 40, "20 times to the desktop and back, while much comes", (good, p.log()))
    storm.terminate(); time.sleep(4.5)
    check(p.log().count("connected to") == 1 and "ended" not in p.log(), "all that on one connection, also when nothing comes for 4 s", p.log())
    x.kill(); p.says("ended after"); p.off()


def hostile():                                                 # whoever answers at an address may be anybody
    def old(kind, *more):                                      # version 3.3: the server alone picks the way to log in
        return b"RFB 003.003\n", struct.pack(">I", kind) + b"".join(more)

    def account(length, prime):                                # it wants an account, as a Mac does. Its numbers are for the key
        return b"RFB 003.008\n", bytes((1, 30)), struct.pack(">HH", 2, length) + prime + bytes(length)

    def screen(w, h):                                          # it takes the password, and then its screen has that size
        return b"RFB 003.008\n", bytes((1, 2)), bytes(16), bytes(4), struct.pack(">HH", w, h) + bytes((32, 24, 0, 1, 0, 255, 0, 255, 0, 255, 16, 8, 0, 0, 0, 0)) + bytes(4)

    tricks = {"the prime number is 0": account(128, bytes(128)), "   the same in version 3.3, not asked for": old(30, struct.pack(">HH", 2, 128), bytes(256)),
              "   the same for UltraVNC": old(113, bytes(24)), "a key of 0 bytes": account(0, b""), "   of 4 bytes": account(4, b"\xff" * 4),
              "   and one that takes hours": account(65535, b"\xff" * 65535), "a way to log in that we do not know": old(20, struct.pack(">I", 1 << 31)),
              "its screen is too large": screen(65535, 65535), "   or has no size": screen(0, 0)}

    class Hostile(Server):                                     # one trick for each connection, and then it is as good as any other
        left, turns = list(tricks.values()), 0

        def talk(self, s):
            self.turns += 1
            if not self.left: return super().talk(s)
            for part in self.left.pop(0):
                s.sendall(part)
                if not s.recv(4096): return
            s.settimeout(3)
            while s.recv(4096): pass
    s = Hostile(1280, 720, name="\x1b[31mred\nand more"); p = Pi(card="server = 127.0.0.1\nuser = me\npassword = secret12\n")
    for i, what in enumerate(tricks, 2):
        if not check(wait(lambda: s.turns >= i, 12) and p.process.poll() is None, f"{what}: refused, and the next attempt comes", p.log()): break
    check("too large for the memory" in p.log() and "has no size (0x0)" in p.log() and "accept the password" not in p.log(),
          "   it says what is wrong with the screen, and nothing about the password", p.log())
    p.says("PICTURE"); check("\x1b" not in p.log() and "red" in p.log(), "its name cannot write into a terminal", p.log())
    n = s.logins; s.few_colors(50, 40, [(0, 0, 0), (255, 255, 255), (200, 0, 0), (0, 0, 15)]); time.sleep(0.5)
    check(p.shows(s) and s.logins == n, "four colours that look like the head of a wrong picture: they are on the screen", p.log()); p.off()

    a, b = Server(1280, 720, "127.0.0.3", name="true"), Server(640, 480, "127.0.0.2", 5901, name="false")         # both say that they are Anna, one of them is faster
    p = Pi(card="server = 127.0.0.1:5999\ndesktop = yes\nuser = me\npassword = secret12\n", servers="5901 127.0.0.2 Anna\n5900 127.0.0.3 Anna\n"); p.plug(0); p.plug(1)
    time.sleep(3); p.save("same-name"); p.click(300, FIRST + 34); check(wait(lambda: p.shows(a)), "of two with the same name, the one that somebody clicked on", p.log())
    a.stop(); p.servers("5901 127.0.0.2 Anna\n"); p.says("no VNC server runs on it", 12); time.sleep(4)
    check(not b.logins and there(p), "   it goes: the other one does not take its place, and gets no password", p.log()); p.off()


def hands():                                                   # a hand is slower than the monitor, and a mouse may be faster than the desktop
    s, t = Server(1280, 720, slow=8), Server(640, 480, "127.0.0.2", 5901, name="two")
    p = Pi(card="server = find\n", servers="5900 127.0.0.1 Anna\n5901 127.0.0.2 Second\n"); p.plug(0); p.plug(1); p.plug(2)
    p.keys(TAB); p.says("the picture of", 12); time.sleep(1)
    check(there(p) and "PICTURE" not in p.log(), "Tab on the desktop: it is in use, so the remote screen does not come by itself", p.log())
    s.heard.clear(); p.click(*SHOW_IT); p.click(*SHOW_IT); p.keys(ENTER)
    check(wait(lambda: p.shows(s)), "a double-click on \"Show it\", and Enter: the remote screen", p.log()); time.sleep(0.6)
    check(s.heard and not any(e[-1] if len(e) == 2 else e[0] for e in s.heard), "   the other computer hears nothing of the second click, nor of the key", s.heard)
    s.heard.clear(); p.click(640, 360); p.keys(KEY_A)
    check(wait(lambda: (1, 640, 360) in s.heard and (0x61, True) in s.heard), "   and half a second later it hears all", s.heard)
    for early in True, False:
        to_desktop(p); time.sleep(0.2); s.heard.clear()
        if early: p.send(0, (EV_KEY, CTRL, 1)); time.sleep(0.05)
        p.click(*SHOW_IT); wait(lambda: p.shows(s))
        if not early: p.send(0, (EV_KEY, CTRL, 1))
        p.send(0, (EV_KEY, ENTER, 1)); time.sleep(0.7); p.send(0, (EV_KEY, ENTER, 2)); p.keys(KEY_A); p.send(0, (EV_KEY, ENTER, 0)); p.send(0, (EV_KEY, CTRL, 0))
        check(wait(lambda: [e for e in s.heard if len(e) == 2] == [(0xffe3, True), (0x61, True), (0x61, False), (0xffe3, False)]),
              f"   Ctrl that goes down {'before the picture is there' if early else 'at once'} is good for the next key; Enter does nothing, though it stays down", s.heard)

    def small():                                               # as on a small Pi: the program gets little of the time
        while not done.wait(0.06): p.process.send_signal(signal.SIGCONT); time.sleep(0.002); p.process.send_signal(signal.SIGSTOP)
        p.process.send_signal(signal.SIGCONT)
    s.resize(2560, 1440); wait(lambda: "2560x1440 shown" in p.log(), 20); to_desktop(p); time.sleep(0.2); s.heard.clear()
    n, done, slow, start = p.log().count("PICTURE"), threading.Event(), threading.Thread(target=small), time.time()
    p.process.send_signal(signal.SIGSTOP); p.click(*SHOW_IT); slow.start(); wait(lambda: p.log().count("PICTURE") > n, 60); took = time.time() - start; done.set(); slow.join(); p.click(*SHOW_IT); time.sleep(0.6)
    check(took > 0.6 and s.heard and not any(e[0] for e in s.heard), f"   the same second click where the picture takes long, {took:.1f} s", s.heard)
    n = p.log().count("PICTURE"); s.resize(1280, 720); wait(lambda: p.log().count("PICTURE") > n, 20)
    s.slow = 3; n = p.log().count("PICTURE"); s.hang_up()
    check(wait(lambda: there(p)), "the connection breaks: the desktop")
    p.click(300, FIRST + 34); p.keys(TAB); p.keys(TAB); p.keys(ENTER); p.send(0, (EV_KEY, TAB, 1)); time.sleep(1.2)
    for _ in range(5): p.send(0, (EV_KEY, TAB, 2)); time.sleep(0.03)                 # this one stays down
    p.send(0, (EV_KEY, TAB, 0))
    check(wait(lambda: p.log().count("PICTURE") == n + 1 and p.shows(s)) and not t.logins,
          "   who still clicks and types chooses nothing with that, and the remote screen comes back by itself", p.log())
    to_desktop(p); p.point(300, 200); seen, end = set(), time.time() + 2

    def shake():
        for i in range(2000):
            p.send(2, (EV_REL, 0, 1 if i % 400 < 200 else -1)); time.sleep(0.0005)
    hand = threading.Thread(target=shake); hand.start()
    while hand.is_alive() or time.time() < end: seen.add(p.picture().crop((280, 180, 560, 260)).tobytes()); time.sleep(0.02)
    check(len(seen) > 12, f"a mouse with a thousand reports in a second: the pointer goes along, {len(seen)} different pictures")
    p.click(*SHOW_IT); check(wait(lambda: p.shows(s)), "   back to the remote screen"); time.sleep(0.6); s.heard.clear()
    for i in range(3000): p.send(2, (EV_REL, 0, 1 if i % 200 < 100 else -1))
    p.send(2, (EV_REL, 0, -7)); x, y = p.at
    check(wait(lambda: s.heard and s.heard[-1] == (0, x - 7, y)), f"   3000 reports at once: it gets them in {len(s.heard)} pieces, with the right end", s.heard[-3:])
    p.off()


def monitors():
    s = Server(1280, 720); p = Pi(monitor="1024x600x16 11"); p.plug(1)
    p.says("1280x720 shown as 1024x576"); time.sleep(0.2); p.save("monitor-16")
    p.monitor("1280x720x32 16"); check(wait(lambda: p.shows(s)), "another monitor: the picture fits into it", p.log())
    p.plug(0); to_desktop(p); p.drag(300, 137, 700, 400)
    p.monitor("1920x1080x32 16"); check(wait(lambda: p.window(147, 205)), "another one under the desktop: its windows are at their places", p.log())
    time.sleep(0.5); p.save("monitor-1080"); p.click(421, 444); p.says("shown as 1920x1080")
    p.monitor(""); p.says("no monitor yet"); s.update(0, 0, 100, 100, 0xff0000); time.sleep(1.5)
    p.monitor("1280x720x32 16"); check(wait(lambda: p.shows(s)), "no monitor for a while: then the picture, with what is new", p.log()); p.off()
    p = Pi(monitor="", net="1 1 0 0 -"); time.sleep(2); p.monitor("800x480x32 16"); p.says("No network cable"); time.sleep(0.3); p.save("monitor-800"); p.off()


def words():                                                   # for everything that may be wrong
    card, wifi = "server = 127.0.0.1:5999\n", "wifi = Home\nwifi_password = secret words\nwifi_country = TH\n"
    p = Pi(card=card + "stats = yes\n", net="1 1 0 -1 -"); time.sleep(6.5); p.save("start"); check("on the screen" not in p.log(), "Linux is not ready with the network port: only the cat", p.log())
    p.net("1 1 0 0 -"); time.sleep(2); check("on the screen" not in p.log(), "   nor may the port know at once that there is no cable", p.log())
    p.says("No network cable: Plug a cable into the Ethernet port, or fill in wifi in vnc.txt"); p.save("no-cable")
    p.net("1 1 0 1 -"); p.says("Waiting for a network address: The cable is in"); p.save("no-address"); p.off()
    p = Pi(card=card, net="0 1 1 0 -"); p.says("No network yet: This Pi has no Ethernet port that works, so it needs Wi-Fi"); p.plug(1); p.click(526, 639); time.sleep(0.3); p.save("not-set"); p.off()
    p = Pi(card=card + wifi, net="0 1 1 0 -", wifi="Looking for it. Is it near, does it allow WPA2? Or correct wifi in vnc.txt on the SD card\n")
    p.says('No network yet: Wi-Fi "Home" Looking for it'); p.plug(1); p.click(526, 639); time.sleep(0.2); p.save("looks")
    p.wifi("The password is wrong. Correct wifi_password in vnc.txt on the SD card\n"); p.says("The password is wrong"); time.sleep(0.2); p.save("password")
    p.net("0 1 1 1 -"); p.says("The Wi-Fi is connected; the network has not")
    p.net("0 1 1 1 192.0.2.10"); p.says("no VNC server runs on it"); time.sleep(0.3); p.save("joined"); p.off()
    p = Pi(card="server = 127.0.0.1\nviwe_only = yes\n"); p.says("The settings file has a mistake"); p.save("mistake"); p.off()
    p = Pi(card=card + wifi, net="1 1 1 0 -", wifi="It refuses this Pi. Is the password right?\n"); p.says("A network cable works too"); p.save("refused"); p.off()
    p = Pi(card="server = find\n", servers=""); p.says("No VNC server has announced itself"); time.sleep(0.2); p.save("nobody-announces")
    s = Server(1280, 720); p.servers("5900 127.0.0.1 Anna’s Mac\n5900 fd00::1:2:3:4 Lab\n"); p.says("PICTURE"); p.off()


def late():                                                    # ... for what takes long, and a mistake that only the keyboard has
    card, wifi = "server = 127.0.0.1:5999\n", "wifi = Home\nwifi_password = secret words\nwifi_country = TH\n"
    p = Pi(card=card, net="1 1 0 -1 -"); p.says("Waiting for the network: The Ethernet port is not switched on yet", 30); p.save("off"); p.off()
    p = Pi(card=card + wifi, net="0 0 0 0 -"); p.says("This Pi has no Wi-Fi card that works", 40); p.plug(1); p.click(526, 639); time.sleep(0.3); p.save("no-card"); p.off()
    p = Pi(card=card + wifi + "address = 192.0.2.10/24\nkeyboard = thai\n", net="0 1 1 1 192.0.2.10"); p.says('there is no keyboard "thai"')
    p.plug(1); p.click(526, 639); p.click(602, 639); time.sleep(0.3); p.save("keyboard"); p.off()


try: globals()[sys.argv[2]]()
except Exception: print(pathlib.Path("/t/log").read_text(errors="replace")[-3000:]); raise                     # what the viewer said
print("all ok" if not failed else f"{len(failed)} FAILED: {failed}"); sys.exit(bool(failed))
