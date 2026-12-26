# rpi-vnc-boot

A Raspberry Pi that is only a screen. Power on, and it shows the screen of another computer (VNC): no login, no desktop, no
keyboard needed.

- It is Raspberry Pi OS Lite (64-bit) with one small program added. The program draws straight on the monitor.
- It **finds the computer by itself** on the wired network, or takes the one named in `vnc.txt` on the SD card.
- It **needs a network cable**: Wi-Fi is switched off. A Zero 2 W has no Ethernet port and would need a USB network adapter (not tested).
- With no cable, no server, or a server that restarts, it shows why it waits and its own address, and goes on by itself.

Every picture below is the emulated Pi's own screen, taken from QEMU by `./prove` (all of them: [proof/](proof/)).

| Raspberry Pi 4 Model B: the test computer's screen, no pixel different | With the panel, Ctrl+Alt+S (Pi 3) |
|---|---|
| ![Test picture on the Pi 4](proof/pi4-picture.png) | ![Test picture with CPU, GPU and RAM](proof/pi3-panel.png) |
| **A remote screen of 800x600, scaled** | **No cable** |
| ![Test picture with black borders](proof/pi3-server-800x600.png) | ![No network cable](proof/virt-no-cable.png) |
| **The server is not running yet** | **A mistake in `vnc.txt`** |
| ![Waiting for the remote screen](proof/pi3-server-not-there.png) | ![The settings file has a mistake](proof/pi3-mistake-in-vnc-txt.png) |

What passed, line by line: [proof/results-review.txt](proof/results-review.txt), 41 of 41.

**So far it has run in an emulator only.** What is still unproven on a real Pi is [listed below](#not-proven-until-it-runs-on-a-real-pi).

## Build it, run it

Needs Linux, docker, curl and Python 3, about 7 GB of disk and 4 GB of free memory (`run key` and `run ssh` also OpenSSH). Nothing is installed on the host; everything lands in `.work/`, which git ignores.

```
./build        # download + check the sha256, make the tool container, make .work/out/rpi-vnc-boot.img
./run up       # new SD card, power on; ends when the remote picture is on the Pi's screen
               #   pi4   the same on an emulated Raspberry Pi 4 Model B
               #   log   shows the messages of the start on the Pi's screen until then (it is black without)
./run view     # a link to watch it in a browser, with keyboard and mouse
               #   --tailnet   a link for your other computers      --window   a window on this computer's desktop
./run server desktop     # gives the test computer windows to type and draw in: try keyboard and mouse through the Pi
./run server real HOST   # puts a real computer in the test computer's place; its password: ./run set, see ./run
./run rm       # stop it and throw its card away
./prove        # the cases under "What was tested" again, on new cards; writes proof/
```

On our machine (16 threads, others busy too): `./build image` 23 seconds once the tools are there, `./prove` 200
seconds, 275 with the Pi 4. The emulated Pi 3 shows the remote picture about 39 seconds after power-on; a real one was not measured.

**The page of `./run view` asks for no password:** whoever opens it sees and controls what the Pi shows, and with `server real` that is
a real computer. For that, start with `./run new virt --only you@example.com`: then only this Tailscale login gets in, and no port is
open on this computer. Go on with `./run server real HOST`, `./run set`, `./run power on` and `./run view --tailnet`. Not from this computer itself: to Tailscale all its accounts look like its owner. Use `./run view --window` here.

`./run` without a word lists the rest: a running clock on the test computer, stop, freeze or restart its server, cut the network,
change `vnc.txt`, pull the plug.

| | |
|---|---|
| Base image | Raspberry Pi OS Lite 64-bit, 2026-12-24 (Debian 13 "trixie", kernel 6.18) |
| From | `https://downloads.raspberrypi.com/raspios_lite_arm64/images/raspios_lite_arm64-2026-12-24/2026-12-24-raspios-trixie-arm64-lite.img.xz` |
| sha256 | `32c714792587ada27dc9fb56fce9fe6f5232705d2321635ee6866078427e8e34`, as published beside it. `build` stops if it differs. Their GPG signature was not checked. |

## Write the card

1. Raspberry Pi Imager: choose `.work/out/rpi-vnc-boot.img`, or the `.img.xz` of a release, as a custom image, and a card of 8 GB or more. Say no if it offers its own
   settings. It is one image for all 64-bit models; a Pi 4 Model B has its name and "© 2018" printed on the board.
2. If the other computer asks for a password, or there are several, write that into `vnc.txt` on the card, see below.
3. Put the card, a network cable and a monitor into the Pi, then the power.

## Settings: `vnc.txt`

On the boot partition, the one every computer can open. Change it, put the card back, power on.

| Setting | Meaning |
|---|---|
| `server = find` | takes a VNC server that announces itself on this network, as a Mac does when Screen Sharing is on. If there are several: the first by name, always the same |
| `server = find NAME` | only the one with that name |
| `server = 192.0.2.20` | this address or name, no search; `port = 5900` |
| `user`, `password` | only if the server asks. For a Mac write both, the account whose screen you want to see: with its VNC password alone, ours (macOS 27) showed only a login window |
| `view_only = yes` | keyboard and mouse on the Pi do nothing on the other computer |
| `address = dhcp` | or a fixed one: `192.0.2.10/24`, with `gateway` and `dns` |
| `resolution` | empty: what the monitor prefers, at most 1920x1080 |
| `keyboard = us` | or `gb`, `de`, `us,th` (Alt+Shift changes) |
| `stats = yes` | shows from the start how busy the Pi is. **Ctrl+Alt+S** on its keyboard turns this on and off, also with `view_only` |
| `start` | another command to run instead of the viewer: the place for a server mode later, without a new image |

A mistake in the file is shown on the screen, with its line number.

The screen stays black while the Pi starts. To see the messages of the start, change `cmdline.txt` on the same partition: write
`console=tty1` for `console=tty3`, and delete `quiet`, `loglevel=3` and `systemd.show_status=no`. It must stay one line.

**SSH is off.** It starts only if there is a file `authorized_keys` with a public key on the boot partition; then `ssh root@…` works
with that key. No password is accepted, and the image has no default one.

**The panel (Ctrl+Alt+S):** CPU with temperature, GPU, RAM, new every second. The GPU figure is that of the 3D engine of a Pi 4 or 5,
from the kernel's `gpu_stats`; a Pi 3, a Zero 2 W and the emulator do not have it and say "not reported". The viewer itself draws
with the CPU, so expect about 0 % there.

## VNC is not encrypted

Plain VNC sends the screen, the keys and the mouse readable by anyone on the same network. Its password protects only the login.

- **The safe way:** a cable or a network that only you use, and a server that offers TLS (TigerVNC: `-SecurityTypes TLSVnc`). The
  Pi then encrypts everything. With one cable straight to the other computer nobody hands out addresses: set
  `address = 169.254.10.10/16`. This TLS has no certificates: it stops listeners, not somebody who pretends to be the server.
  A server that insists on certificates (the X509 types) does not work yet.
- **Not safe:** plain VNC over the internet, or on an office or guest network. That needs a tunnel (Tailscale or SSH), and this
  image has none built in.
- `server = find` trusts whoever announces itself, **also with `user` and `password`**: if you fill them in, write the address. On a network with other people, write the address, and set `view_only = yes` if
  nobody needs to type.
- Whoever holds the SD card can read the password in `vnc.txt`.

## What was tested

Everything here is from `./prove`; its output is in [proof/results-first-run.txt](proof/results-first-run.txt) and
[proof/results.txt](proof/results.txt).

Two complete runs on 26 December 2026; before the second one the built image was thrown away and built again from the download.
A third run the same day gave 36 of 37 (its output was not kept): the check of the second keyboard layout began to listen before Alt+Shift had arrived. The check
was wrong, not the viewer. It now presses the keys while it listens, and the fourth run gave 37 of 37
([proof/results-fourth-run.txt](proof/results-fourth-run.txt); other work ran beside it, so its times are not comparable).
With the Pi 4 Model B added, a fifth run gave 40 of 40 ([proof/results-pi4.txt](proof/results-pi4.txt); also with other work beside it).
After a review, with a hostile server added, a sixth run gave 41 of 41 ([proof/results-review.txt](proof/results-review.txt)).
"Equal" means: every pixel on QEMU's own display is the same as on the server's screen at that moment.

| Case | Result: first / second run |
|---|---|
| Power on, first start of a new card, nothing typed | picture after 39.1 s / 39.4 s, equal |
| The same on an emulated Pi 4 Model B (first / second start of one card, fifth run; [log](proof/pi4-first-start.log)) | picture after 34.1 s / 28.2 s, equal; typing works |
| Second start of the same card | picture after 34.3 s / 33.9 s, equal |
| **No cable** at power-on, plugged in later (`virt`) | back after 4.4 s / 4.3 s |
| Cable pulled out and put back (`virt`) | back after 1.6 s / 0.7 s |
| **Server not there** at power-on, comes later | back after 2.5 s / 2.4 s |
| Server down for 6 seconds | back after 2.7 s / 1.1 s |
| **Server restarts** | back after 1.7 s / 1.8 s |
| Server hangs, goes on later | back after 1.3 s / 1.3 s |
| Network dead on the way, the Pi's own cable still in | back after 1.3 s / 1.3 s |
| **A hostile server** (sixth run): a screen of 0x0, and a picture that overruns the memory of libvncclient 0.9.15 | refused with a message, the viewer goes on. Without our check it crashed |
| Server hangs up in the middle of every first picture | the message stays, nothing blinks |
| The remote screen becomes smaller while it is shown, announced as QEMU does it (`virt`) | shown in the new size, equal |
| A remote screen of 3840x2160 in one large piece, as a Mac sends it | shown as 1280x720, equal up to rounding |


**Three emulated machines, because none shows everything:**

| | `./run up` (QEMU `raspi3b`) | `./run up pi4` (QEMU `raspi4b`) | `./run up virt` |
|---|---|---|---|
| What it is | a Raspberry Pi 3 | a Raspberry Pi 4 Model B | no Raspberry Pi, a general arm64 machine |
| Proves | the Pi's own kernel, device tree, the file system on the SD card and first-start resizing; the whole way to the picture | the same with the Pi 4's device tree | the same image notices a cable that is pulled; drawing through KMS, the display interface a real Pi has |
| Does not prove | its network card is a USB one from QEMU, and does not notice the cable; the screen is the simple framebuffer | QEMU has neither the network port nor the USB sockets of a Pi 4, so cable and keyboard hang on the USB controller inside the chip, switched on for QEMU only ([pi4-tree.py](tools/pi4-tree.py)); the screen is the simple framebuffer | the Pi's kernel: this is Debian's, because the Pi's has no driver for that hardware |

Left out in QEMU only, never in the image: the watchdog driver (QEMU resets the Pi as soon as it starts), and `fstrim`. Added in QEMU only, for the
Pi 4: a stand-in for its random number generator, which QEMU lacks and the first start needs.

## Not proven until it runs on a real Pi

- **The start itself:** QEMU skips the Pi's firmware, so nothing has read `config.txt` or loaded the kernel from this card yet.
- **The power button of a Pi 5** should shut the Pi down; only the lack of a grab was checked, not the button.
- **HDMI:** the display driver of a Pi (`vc4`), the choice of resolution, plugging the monitor in later.
- **The real Ethernet port** of each model, and that it notices the cable.
- **The SD card:** writing the image, its speed, a power cut while running.
- **Speed:** times and smoothness here are an emulator's. Large, fast-moving pictures were not measured. The network card of the
  emulated Pi 3 manages about 0.3 MB a second, so a large screen takes long to appear there; `./run up virt` has a fast one.
- **Models:** a Pi 3 and a Pi 4 Model B are emulated. The base image also supports Zero 2 W and 5; the image was never started on those.
- **Copying more than 1 MB of text** on the other computer ends the connection (a limit of libvncclient); the Pi connects again.
- **Which desktop a Mac shows** (seen on one, macOS 27; decided when the Pi signs in): if the account in `vnc.txt` is the one at the Mac's
  display, the Pi shows the display, and follows it when somebody else takes over there. If another account is at the display, the Pi
  shows a desktop of its own account. We found no setting that always gives the second.
- **Other VNC servers.** The tests use TigerVNC. One real Mac was shown by hand, from the emulated Pi (macOS 27, a screen of 3840x2160,
  with an account and with the VNC password), but only watched. Whether typing and clicking work on a Mac, and Windows, is not checked.

## How it works

1. `tools/make-image.sh` copies the official image and edits the two file systems inside the file. No root, no mount, no emulator.
2. `vnc-boot-net.service` reads `vnc.txt` and runs `dhcpcd` for the wired card. NetworkManager is off: in
   the untouched image, in the emulator, it was still starting after 2 minutes 18 seconds ([log](proof/untouched-image.log)).
3. `vnc-boot.service` runs the viewer (`src/`, C, on libvncclient) on the first text console, as a user of its own, not root.
4. The viewer finds the server over mDNS, connects, and scales the picture to the monitor.

[image/services-off.txt](image/services-off.txt) lists every service of the original that is switched off, each with the reason.
Updates: there are none on the Pi. Take the next Raspberry Pi OS release in `build`, build, and write a new card. The log is kept in
memory only, so the card is hardly written to.

## Licence

GPL-2.0-or-later. The parts of the image and where their source is: [LICENCES.md](LICENCES.md). Not a product of Raspberry Pi Ltd.
