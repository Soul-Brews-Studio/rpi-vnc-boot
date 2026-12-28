# rpi-vnc-boot

A Raspberry Pi that is only a screen. Power on, and it shows the screen of another computer (VNC): no login, no keyboard needed. While it
waits, and whenever you want, there is **Cat Lab OS**, a small desktop with a kitten, windows, a dock and a menu.

<p align="center"><img src="https://raw.githubusercontent.com/wiki/Soul-Brews-Studio/rpi-vnc-boot/gallery/power-on.gif" width="100%" alt="Power on: the kitten in ink, then the desktop of Cat Lab OS, then a click, and the screen of the other computer is there"></p>
<p align="center"><sub><b>Power on, and it finds the other computer.</b> 3x speed, on an emulated Raspberry Pi 4, with <code>desktop = yes</code>. Without that line the other screen comes by itself</sub></p>

<table>
<tr>
<td width="50%"><img src="https://raw.githubusercontent.com/wiki/Soul-Brews-Studio/rpi-vnc-boot/gallery/desktop-windows.gif" width="100%" alt="Windows for the cable, the address, the server and the picture; one is dragged; the menu"><br><sub><b>The desktop:</b> what the network does, which computers share their screen. <b>Ctrl+Alt+D</b> brings it back at any time, and the connection stays</sub></td>
<td width="50%"><img src="https://raw.githubusercontent.com/wiki/Soul-Brews-Studio/rpi-vnc-boot/gallery/work.gif" width="100%" alt="Typing and drawing a cat on the remote computer"><br><sub><b>Work on the other computer</b> with mouse and keyboard (2.5x speed)</sub></td>
</tr>
<tr>
<td width="50%"><img src="https://raw.githubusercontent.com/wiki/Soul-Brews-Studio/rpi-vnc-boot/gallery/cable-out.png" width="100%" alt="The kitten holds a cable: No network cable"><br><sub>No cable: it says so, and goes on by itself when there is one</sub></td>
<td width="50%"><img src="https://raw.githubusercontent.com/wiki/Soul-Brews-Studio/rpi-vnc-boot/gallery/panel-on-off.gif" width="100%" alt="A panel with processor, graphics, memory and network over the remote screen"><br><sub><b>Ctrl+Alt+S:</b> what the Pi itself is doing</sub></td>
</tr>
</table>

<details>
<summary><b>More pictures</b></summary>

<table>
<tr>
<td width="50%"><img src="https://raw.githubusercontent.com/wiki/Soul-Brews-Studio/rpi-vnc-boot/gallery/desktop.png" width="100%" alt="The desktop, connected"><br><sub>Connected: a click on "Show it", or on a server in the list</sub></td>
<td width="50%"><img src="https://raw.githubusercontent.com/wiki/Soul-Brews-Studio/rpi-vnc-boot/gallery/windows.png" width="100%" alt="The desktop with all four windows and the panel"><br><sub>All of its windows, and the panel</sub></td>
</tr>
<tr>
<td width="50%"><img src="https://raw.githubusercontent.com/wiki/Soul-Brews-Studio/rpi-vnc-boot/gallery/server-down.png" width="100%" alt="Message: no VNC server runs on it"><br><sub>The other computer shares no screen: it waits and tries again</sub></td>
<td width="50%"><img src="https://raw.githubusercontent.com/wiki/Soul-Brews-Studio/rpi-vnc-boot/gallery/wrong-password.png" width="100%" alt="Message: the Wi-Fi password is wrong"><br><sub>The Wi-Fi refuses the password</sub></td>
</tr>
<tr>
<td width="50%"><img src="https://raw.githubusercontent.com/wiki/Soul-Brews-Studio/rpi-vnc-boot/gallery/mistake.png" width="100%" alt="Message: a mistake in vnc.txt"><br><sub>A mistake in the settings</sub></td>
<td width="50%"><img src="https://raw.githubusercontent.com/wiki/Soul-Brews-Studio/rpi-vnc-boot/gallery/remote.png" width="100%" alt="The remote test desktop"><br><sub>The screen of the test computer, as the Pi shows it</sub></td>
</tr>
</table>

</details>

Everything here was recorded on emulated Raspberry Pis (QEMU), with our own test computer as the other one. The kitten is AI-made.

- It is Raspberry Pi OS Lite (64-bit) with one small program added. The program draws straight on the monitor, its desktop too: no X11, no
  Wayland, no package more.
- It **finds the computer by itself** on the network, or takes the one named in `vnc.txt` on the SD card. The desktop lists all that announce
  themselves, and a click connects.
- **Network cable or Wi-Fi.** The cable needs no settings. For Wi-Fi write its name, password and country into `vnc.txt`.
- **One image** for the 64-bit models, also for those without an Ethernet port, like the Raspberry Pi 3 Model A+: they need Wi-Fi.
- With no network, no server, or a server that restarts, the desktop shows why it waits and its own address, and goes on by itself.

The picture on the Pi was compared with the test computer's own screen: no pixel different.
[The cases, with pictures and logs](https://github.com/Soul-Brews-Studio/rpi-vnc-boot/wiki/What-was-tested)

**So far it has run in an emulator only, never on a real Pi of any model.** There:

| Emulated | Memory | Network |
|---|---|---|
| Raspberry Pi 3 Model B | 1 GB | cable |
| Raspberry Pi 3 Model A+ | 512 MB | Wi-Fi |
| Raspberry Pi 4 Model B | 2 GB | cable, Wi-Fi |

The Wi-Fi there is a simulated radio: the driver of a Pi's own Wi-Fi chip, the only network of a 3 Model A+, has never run. The same
goes for its display driver, which takes some memory too. Without it, 512 MB were enough for a remote screen of 6144x3456 on a 1920x1080
monitor. How large it may be on a real one is not known; a screen that is too large for the memory is refused with a message.
[What is still unproven on a real Pi](https://github.com/Soul-Brews-Studio/rpi-vnc-boot/wiki/What-was-tested#not-proven-until-it-runs-on-a-real-pi)

## Write the card

1. **The other computer must run a VNC server.** On a Mac switch on Screen Sharing (System Settings, General, Sharing).
2. Raspberry Pi Imager: choose the `.img.xz` of the [latest release](https://github.com/Soul-Brews-Studio/rpi-vnc-boot/releases/latest)
   as a custom image, and a card of 8 GB or more. Say no if it offers its own settings. It is one image for all 64-bit models; each has its
   name printed on the board, like "Raspberry Pi 3 Model A+".
3. The Imager ejects the card at the end: take it out, put it in again, and open the drive `bootfs`. (Windows may offer to format the
   other part of the card: say no.) In `vnc.txt` write
   - for a Mac: `user` and `password`, the account whose screen you want to see;
   - for a server that does not announce itself, as TigerVNC: its address behind `server =`, and its `password` if it has one;
   - for Wi-Fi: its three lines. A Pi without an Ethernet port, like the 3 Model A+, always needs them.
4. Put the card, a monitor, and without Wi-Fi a network cable into the Pi, then the power. After some seconds a kitten in ink is there, and
   when Linux is ready, the desktop: about half a minute in the emulator, a real Pi was not measured. The first start writes to the card:
   leave the power on until the desktop or the remote screen is there. If the screen stays black after a power cut, write the card again.

[vnc.txt](image/boot/vnc.txt) explains each of its lines, and a mistake in it is shown on the screen.
[More about the settings](https://github.com/Soul-Brews-Studio/rpi-vnc-boot/wiki/Settings): the desktop (Ctrl+Alt+D) and its panel
(Ctrl+Alt+S), which desktop a Mac shows, SSH, the messages of the start.

## VNC is not encrypted

Plain VNC sends the screen, the keys and the mouse readable by anyone on the same network. Its password protects only the login.

- **The safe way:** a cable or a network that only you use, and a server that offers TLS (TigerVNC: `-SecurityTypes TLSVnc`). The
  Pi then encrypts everything. This TLS has no certificates: it stops listeners, not somebody who pretends to be the server.
- **Not safe:** plain VNC over the internet, or on an office or guest network. That needs a tunnel (Tailscale or SSH), and this
  image has none built in.
- `server = find` trusts whoever announces itself, **also with `user` and `password`**. On a network with other people write the address,
  and set `view_only = yes` if nobody needs to type.
- Whoever holds the SD card can read the passwords in `vnc.txt`, that of the Wi-Fi too.
- Over Wi-Fi, WPA2 protects the way through the air, but not from others in the same network. An open Wi-Fi protects nothing.
- SSH is off unless you put a key on the card. The image has no default password.

## Build it, try it without a Pi

Needs Linux, docker, curl, git and Python 3. Nothing is installed; everything lands in `.work/`, which git ignores.
[just](https://just.systems) only makes the commands shorter.

```
just build     # download + check the sha256, make the tool container, make .work/out/rpi-vnc-boot.img
just up pi4    # an emulated Raspberry Pi 4 and a test computer; when its picture is there: a link to the Pi's screen
just up pi3a   # the same with a Raspberry Pi 3 Model A+
just rm        # stop it and throw its card away
just test      # the program on this computer, with a played monitor, mouse and network
just prove     # all cases again, on new cards
```

**The page behind that link asks for no password.** In a tailnet it opens for everybody in it: whoever opens it sees and controls what the
Pi shows. [How to let in one person only, Wi-Fi, other machines, a real computer behind the
Pi](https://github.com/Soul-Brews-Studio/rpi-vnc-boot/wiki/Try-it-in-the-emulator)

**In a web browser:** `just web` makes a page in which this card starts, on an emulated Raspberry Pi 4 (QEMU as WebAssembly, from
[rpi-vnc-openwrt](https://github.com/Soul-Brews-Studio/rpi-vnc-openwrt)). The first 43 seconds of the start are a film. At their end the same Pi was
saved, and your browser goes on from there: network, services, the viewer, the screen of a demo computer that the page plays. It loads 39 MB.
`just web serve` shows the page on this computer. So far only Chrome on a desktop computer was tried.

## Read the code

| | |
|---|---|
| [src/view.c](src/view.c) | **the main loop**: the desktop or the remote screen on the monitor, and what a hand does to it |
| [src/remote.c](src/remote.c) | the other computer, in threads of its own: finds the server, connects, keeps its picture, and begins again whenever that ends |
| [src/screen.c](src/screen.c), [scale.c](src/scale.c) | the monitor (DRM/KMS), and a picture that fits it |
| [src/input.c](src/input.c) | keyboard and mouse |
| [src/find.c](src/find.c), [net.c](src/net.c) | looks for servers on the network (mDNS); is there a cable, a Wi-Fi, an address |
| [src/setup.c](src/setup.c), [config.c](src/config.c), [wifi.c](src/wifi.c) | before the viewer starts: reads `vnc.txt`, makes the network's settings from it, joins the Wi-Fi |
| [desktop.h and six files more](https://github.com/Soul-Brews-Studio/rpi-vnc-baremetal/blob/main/src/core/desktop.h) | how the desktop looks, and what a click does. They are in rpi-vnc-baremetal; `build` takes them from there |
| [image/](image/), [tools/make-image.sh](tools/make-image.sh) | what is added to Raspberry Pi OS, and how it gets into the image |
| [run](run), [prove](prove), [tools/](tools/) | the emulated Pi with its test computer, and the cases |
| [test/](test/) | the program without a Pi: under checkers for memory and threads |
| [web/](web/) | the card in a web page: how its start is filmed and the Pi saved, and the page in which it goes on |

[How it works](https://github.com/Soul-Brews-Studio/rpi-vnc-boot/wiki/How-it-works), from the official image to the picture.
Two smaller relatives with the same desktop, but without encryption: [rpi-vnc-openwrt](https://github.com/Soul-Brews-Studio/rpi-vnc-openwrt),
a 13 MB card with OpenWrt, and [rpi-vnc-baremetal](https://github.com/Soul-Brews-Studio/rpi-vnc-baremetal), without any Linux.

## Licence

The files here: GPL-2.0-or-later. The finished program: GPL-3.0-or-later, because the desktop is. The parts of the image and where their source
is: [LICENCES.md](LICENCES.md). Not a product of Raspberry Pi Ltd.
