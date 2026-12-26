"""steady.py SECONDS: looks at the Pi's screen again and again. Ends with 0 if the waiting message never went away, not even for a moment."""
import json, socket, sys, time
from PIL import Image

s = socket.socket(socket.AF_UNIX)
s.connect("/pi/qmp.sock")
f = s.makefile("rw")
f.readline()


def qmp(command, **arguments):
    f.write(json.dumps({"execute": command, "arguments": arguments}) + "\n")
    f.flush()
    while "return" not in (answer := json.loads(f.readline())):
        if "error" in answer:
            sys.exit(answer["error"]["desc"])


qmp("qmp_capabilities")
looks, gone, end = 0, 0, time.time() + float(sys.argv[1])
while time.time() < end:
    qmp("screendump", filename="steady.ppm")
    looks += 1
    gone += Image.open("/pi/steady.ppm").getpixel((5, 5)) != (0x10, 0x15, 0x1c)      # the background of the message, see screen.c
print(f"{looks} looks at the screen in {sys.argv[1]} s, {gone} of them without the message")
sys.exit(gone > 0)
