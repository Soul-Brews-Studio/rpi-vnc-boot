"""card.py FOLDER: the SD card for the page. A card has 4 GB; the Pi that was saved needs little of it any more. So this makes FOLDER/card.qcow2, which
has only the pieces of 64 KB that start.mjs saw it read after that moment (reads.txt), and the whole of the viewer's program and of the libraries that
show a picture: some of their code runs only when there is a computer to show. Whatever else the Pi read from it would be zeros."""
import json, os, pathlib, re, subprocess, sys

os.chdir(sys.argv[1])
PIECE, SIZE = 65536, os.path.getsize("card.img")
root = json.loads(subprocess.run(["sfdisk", "-J", "card.img"], capture_output=True, check=True).stdout)["partitiontable"]["partitions"][1]["start"] * 512
want = {int(at, 16) // PIECE for at in pathlib.Path("reads.txt").read_text().split()}
print(f"read after the saving: {len(want)} pieces")


def debugfs(command):
    return subprocess.run(["debugfs", "-R", command, f"card.img?offset={root}"], capture_output=True, check=True).stdout


def find(name, folders):                                       # the file itself, behind its links
    for folder in folders:
        about = debugfs(f"stat {folder}/{name}").decode()
        if link := re.search(r'link dest: "(.*)"', about):
            return find(link[1], [folder])
        if "Type: regular" in about:
            return f"{folder}/{name}"
    sys.exit(f"there is no {name} on the card")


LIBRARIES = "/usr/lib/aarch64-linux-gnu"
files = [find("vnc-boot", ["/opt/vnc-boot"])]
for name in "vncclient.so.1 lzo2.so.2 xkbcommon.so.0 drm.so.2 gcrypt.so.20 jpeg.so.62 z.so.1 c.so.6".split():
    files.append(find(f"lib{name}", ["/opt/vnc-boot/lib", LIBRARIES]))
for path in files:
    want |= {(root + int(block) * 4096) // PIECE for block in debugfs(f"blocks {path}").split()}
print(f"with the viewer and its libraries: {len(want)} pieces")

written = json.loads(subprocess.run(["qemu-img", "map", "--output=json", "saved.qcow2"], capture_output=True, check=True).stdout)
with open("card.raw", "wb") as out, open("card.img", "rb") as card, open("saved.qcow2", "rb") as saved:
    out.truncate(SIZE)
    for n in sorted(want):
        out.seek(n * PIECE)
        out.write(os.pread(card.fileno(), PIECE, n * PIECE))
    for part in written:                                       # what the Pi itself had written before it was saved
        at, end = part["start"], part["start"] + part["length"]
        while part["depth"] == 0 and part["data"] and at < end:
            step = min(PIECE - at % PIECE, end - at)
            if at // PIECE in want:
                out.seek(at)
                out.write(os.pread(saved.fileno(), step, part["offset"] + at - part["start"]))
            at += step
subprocess.run(["qemu-img", "convert", "-S", "4k", "-O", "qcow2", "card.raw", "card.qcow2"], check=True)
os.unlink("card.raw")
size = os.path.getsize("card.qcow2")
pathlib.Path("size").write_bytes(size.to_bytes(4, "little"))   # goes in front of it on its way to the browser
print(f"card.qcow2: {size / 1e6:.1f} MB")
