# rpi-vnc-boot

A Raspberry Pi that is only a screen. Power on, and it shows the screen of another computer (VNC): no login, no desktop, no
keyboard needed.

- It is Raspberry Pi OS Lite (64-bit) with one small program added. The program draws straight on the monitor.
- It **finds the computer by itself** on the network, or takes the one named in `vnc.txt` on the SD card.
- **Network cable or Wi-Fi.** The cable needs no settings. For Wi-Fi write its name, password and country into `vnc.txt`; without them the
  radio stays off. If both work when it connects, it uses the cable.
- With no cable, no server, or a server that restarts, it shows why it waits and its own address, and goes on by itself.

Every picture below is the screen of an emulated machine, taken from QEMU by `./prove` (all of them: [proof/](proof/)).

| Raspberry Pi 4 Model B: the test computer's screen, no pixel different | With the panel, Ctrl+Alt+S (Pi 3) |
|---|---|
| ![Test picture on the Pi 4](proof/pi4-picture.png) | ![Test picture with CPU, GPU and RAM](proof/pi3-panel.png) |
| **A remote screen of 800x600, scaled** | **No cable** (on `virt`, not a Pi: see [below](#what-was-tested)) |
| ![Test picture with black borders](proof/pi3-server-800x600.png) | ![No network cable](proof/virt-no-cable.png) |
| **The server is not running yet** | **A mistake in `vnc.txt`** |
| ![Waiting for the remote screen](proof/pi3-server-not-there.png) | ![The settings file has a mistake](proof/pi3-mistake-in-vnc-txt.png) |
| **Over Wi-Fi: Pi 4, no cable, a simulated radio with real WPA2** | **The Wi-Fi password is wrong** |
| ![Test picture over Wi-Fi](proof/pi4-wifi-picture.png) | ![No network yet, the password is wrong](proof/pi4-wifi-wrong-password.png) |

What passed, line by line: [proof/results.txt](proof/results.txt), 48 of 48.

**So far it has run in an emulator only.** What is still unproven on a real Pi is [listed below](#not-proven-until-it-runs-on-a-real-pi).

## Build it, run it

To use it, nothing has to be built: the image is in the [latest release](https://github.com/Soul-Brews-Studio/rpi-vnc-boot/releases/latest), and [Write the card](#write-the-card) says how to go on.

Needs Linux, docker, curl and Python 3, about 7 GB of disk and 4 GB of free memory, 8 GB for `./prove` (`run key` and `run ssh` also OpenSSH).
Nothing is installed on the host; everything lands in `.work/`, which git ignores.
[just](https://just.systems) is a convenience: each recipe is one line around `./build`, `./run` or `./prove`, which work without it.

```
just build     # download + check the sha256, make the tool container, make .work/out/rpi-vnc-boot.img
just up        # new SD card, power on; when the remote picture is on the Pi's screen: a link to it
               #   just up pi4        the same on an emulated Raspberry Pi 4 Model B
               #   just up pi4 wifi   without a cable
               #   just up log        shows the messages of the start on the Pi's screen until then (it is black without);
               #                      to watch them: just view in a second terminal
just view      # the link again, with keyboard and mouse. Is this computer in a tailnet, it opens for everybody in it
               #                      (HTTPS certificates have to be on in the tailnet's admin console)
               #   --local   for this computer only      --window   a window on this computer's desktop
just server desktop      # gives the test computer windows to type and draw in: try keyboard and mouse through the Pi
just server real HOST    # puts a real computer in the test computer's place; its password: just set, see ./run
just rm        # stop it and throw its card away
just prove     # the cases under "What was tested" again, on new cards; writes proof/
```

On our machine (16 threads, others busy too): `./build image` 23 seconds once the tools are there, `./prove` 391 seconds.

**The page of `just view` asks for no password:** whoever opens it sees and controls what the Pi shows, and with `server real` that is
a real computer (then there is no tailnet link, unless you ask for it with `--tailnet`). For that, start with `./run new virt --only you@example.com`: then only this Tailscale login gets in, and no port is
open on this computer. Go on with `./run server real HOST`, `./run set`, `./run power on` and `./run view`. Not from this computer itself: to Tailscale all its accounts look like its owner. Use `./run view --window` here.

`just` and `./run` without a word list the rest: a running clock on the test computer, stop, freeze or restart its server, cut the network,
change `vnc.txt`, pull the plug.

| | |
|---|---|
| Base image | Raspberry Pi OS Lite 64-bit, 2026-12-24 (Debian 13 "trixie", kernel 6.18) |
| From | `https://downloads.raspberrypi.com/raspios_lite_arm64/images/raspios_lite_arm64-2026-12-24/2026-12-24-raspios-trixie-arm64-lite.img.xz` |
| sha256 | `32c714792587ada27dc9fb56fce9fe6f5232705d2321635ee6866078427e8e34`, as published beside it. `build` stops if it differs. Their GPG signature was not checked. |

## Write the card

1. **The other computer must run a VNC server.** On a Mac switch on Screen Sharing (System Settings, General, Sharing).
2. Raspberry Pi Imager: choose the `.img.xz` of the [latest release](https://github.com/Soul-Brews-Studio/rpi-vnc-boot/releases/latest) as a custom image
   (or your own `.work/out/rpi-vnc-boot.img`; file windows hide `.work`: type the path), and a card of 8 GB or more. Say no if it offers its own settings.
   It is one image for all 64-bit models; a Pi 4 Model B has its name and "© 2018" printed on the board.
3. The Imager ejects the card at the end: take it out, put it in again, and open the drive `bootfs`. (Windows may offer to format the other part of the card: say no.)
   In `vnc.txt`, see [below](#settings-vnctxt), write
   - for a Mac: `user` and `password`, the account whose screen you want to see;
   - for a server that does not announce itself, as TigerVNC: its address behind `server =`, and its `password` if it has one;
   - for Wi-Fi: its three lines.
4. Put the card, a monitor, and without Wi-Fi a network cable into the Pi, then the power. The screen stays black at first: about half a minute in
   the emulator, a real Pi was not measured.

## Settings: `vnc.txt`

On the boot partition, the one every computer can open. Change it, put the card back, power on.

| Setting | Meaning |
|---|---|
| `server = find` | takes a VNC server that announces itself on this network, as a Mac does when Screen Sharing is on. If several answer: the first of them by name. If it must be a certain one, write its NAME or address |
| `server = find NAME` | only the one with that name |
| `server = 192.0.2.20` | this address, or a name that your network knows, no search; `port = 5900` |
| `user`, `password` | only if the server asks. For a Mac write both, the account whose screen you want to see: with its VNC password alone, ours (macOS 27) showed only a login window |
| `view_only = yes` | keyboard and mouse on the Pi do nothing on the other computer |
| `wifi`, `wifi_password`, `wifi_country` | name, password and country of your Wi-Fi: `TH`, `DE`, `US` ... WPA2, also of a mixed WPA2/WPA3 network, or none at all. Not: WPA3 alone, or networks with user names |
| `address = dhcp` | or a fixed one: `192.0.2.10/24`, with `gateway` and `dns`. With `wifi` it is the address of the Wi-Fi card |
| `resolution` | empty: what the monitor prefers; if that is wider than 1920, 1920x1080 where the monitor has it |
| `keyboard = us` | or `gb`, `de`, `us,th` (Alt+Shift changes) |
| `stats = yes` | shows from the start how busy the Pi is. **Ctrl+Alt+S** on its keyboard turns this on and off, also with `view_only` |
| `start` | another command to run instead of the viewer: the place for a server mode later, without a new image |

A mistake in the file is shown on the screen, mostly with its line number.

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
- Whoever holds the SD card can read the passwords in `vnc.txt`, that of the Wi-Fi too.
- Over Wi-Fi, WPA2 protects the way through the air, but not from others in the same network. An open Wi-Fi protects nothing.

## What was tested

Everything in this table is from one run of `./prove` on 26 December 2026, with a freshly built image and new cards: [proof/results.txt](proof/results.txt), 48 of 48.
"Equal" means: every pixel on QEMU's own display is the same as on the server's screen at that moment.

| Case | Result |
|---|---|
| Power on, first start of a new card, nothing typed ([log](proof/pi3-first-start.log)) | picture after 44.4 s, equal |
| Second start of the same card | picture after 38.3 s, equal |
| Raspberry Pi 4 Model B: first and second start ([log](proof/pi4-first-start.log)) | picture after 40.3 s and 31.7 s, equal; typing works |
| **Wi-Fi**, WPA2, a fixed address, Pi 4 without a cable ([log](proof/pi4-wifi.log)) | picture after 58.2 s, equal |
| Wi-Fi without a password, address by DHCP | picture after 50.6 s, equal |
| Wrong Wi-Fi password | the screen says so, and never that it is connected |
| The access point is off for 15 seconds | back 37.4 s after it went off |
| **No cable** at power-on, plugged in later (`virt`) | back after 4.3 s |
| Cable pulled out and put back (`virt`) | back after 1.7 s |
| **Server not there** at power-on, comes later | back after 2.3 s |
| Server down for 6 seconds | back after 1.5 s |
| **Server restarts** | back after 2.0 s |
| Server hangs, goes on later | back after 1.3 s |
| Network dead on the way, the Pi's own cable still in | back after 1.7 s |
| **A hostile server**: a screen of 0x0, and a picture that overruns the memory of libvncclient 0.9.15 | refused with a message, the viewer goes on. Without our check it crashed |
| Server hangs up in the middle of every first picture | the message stays, nothing blinks |
| The remote screen becomes smaller while it is shown, announced as QEMU does it (`virt`) | shown in the new size, equal |
| A remote screen of 3840x2160 in one large piece, as a Mac sends it | shown as 1280x720, equal up to rounding |
| Password over TLS, fixed address, `view_only`, a key for SSH | all as set: TLS says the server, no key press arrives, SSH takes the key and no password |
| Keyboard: typing, and `us,th` with Alt+Shift | the server got every key |
| A mistake in `vnc.txt` | the screen says which |

Several emulated Pis and other work ran at the same time, which makes the times longer. With less of it, the first start took 39.4 s and the second 33.9 s
([proof/results-second-run.txt](proof/results-second-run.txt)). The outputs of the other earlier runs are in [proof/](proof/) too (`results-*.txt`). One more, the third, gave 36 of 37, and its output was not
kept: the check of the second keyboard layout began to listen too late. The check was wrong, not the viewer.

**Not covered by any test:** finding a real Mac by itself (the one Mac stood behind [relay.py](tools/relay.py)), mouse and touchscreens, a cable and Wi-Fi at the
same time, a mixed WPA2/WPA3 network, several servers at once, a server given by name or on another port, `gateway` and `dns`, `stats = yes`, the keyboards
`gb` and `de`, the change of `cmdline.txt`, one cable straight to the other computer, and the GPU figure.

**Three emulated machines, because none shows everything:**

| | `./run up` (QEMU `raspi3b`) | `./run up pi4` (QEMU `raspi4b`) | `./run up virt` |
|---|---|---|---|
| What it is | a Raspberry Pi 3 | a Raspberry Pi 4 Model B | no Raspberry Pi, a general arm64 machine |
| Proves | the Pi's own kernel, device tree, the file system on the SD card and first-start resizing; the whole way to the picture | the same with the Pi 4's device tree | the same image notices a cable that is pulled; drawing through KMS, the display interface a real Pi has |
| Does not prove | its network card is a USB one from QEMU, and does not notice the cable; the screen is the simple framebuffer | QEMU has neither the network port nor the USB sockets of a Pi 4, so cable and keyboard hang on the USB controller inside the chip, switched on for QEMU only ([pi4-tree.py](tools/pi4-tree.py)); the screen is the simple framebuffer | the Pi's kernel: this is Debian's, because the Pi's has no driver for that hardware |

Left out in QEMU only, never in the image: the watchdog driver (QEMU resets the Pi as soon as it starts), and `fstrim`. Added in QEMU only, for the
Pi 4: a stand-in for its random number generator, which QEMU lacks and the first start needs. For the Wi-Fi cases: a start-up script
([radio.sh](tools/radio.sh)) that makes two simulated radios, turns one into the access point, and takes the cable away from the Pi.

## Not proven until it runs on a real Pi

- **The start itself:** QEMU skips the Pi's firmware, so nothing has read `config.txt` or loaded the kernel from this card yet.
- **The power button of a Pi 5** should shut the Pi down; only the lack of a grab was checked, not the button.
- **HDMI:** the display driver of a Pi (`vc4`), the choice of resolution, plugging the monitor in later.
- **The real Ethernet port** of each model, and that it notices the cable.
- **A real Wi-Fi card.** The test uses the simulated radio of the Pi's own kernel (`mac80211_hwsim`) with real WPA2. The driver of a real
  Pi (`brcmfmac`), its 5 GHz channels, its range and its speed were not tried.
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
2. `vnc-boot-net.service` reads `vnc.txt` and runs `dhcpcd`; if a Wi-Fi is named there, it switches the radio on and starts
   `vnc-boot-wifi.service` (`wpa_supplicant`). NetworkManager is off: in
   the untouched image, in the emulator, it was still starting after 2 minutes 18 seconds ([log](proof/untouched-image.log)).
3. `vnc-boot.service` runs the viewer (`src/`, C, on libvncclient) on the first text console, as a user of its own, not root.
4. The viewer finds the server over mDNS, connects, and scales the picture to the monitor.

[image/services-off.txt](image/services-off.txt) lists every service of the original that is switched off, each with the reason.
Updates: there are none on the Pi. Take the next Raspberry Pi OS release in `build`, build, and write a new card. The log is kept in
memory only, so the card is hardly written to.

## Licence

GPL-2.0-or-later. The parts of the image and where their source is: [LICENCES.md](LICENCES.md). Not a product of Raspberry Pi Ltd.
