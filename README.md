# rpi-vnc-boot

A Raspberry Pi that is only a screen. Power on, and it shows the screen of another computer (VNC): no login, no desktop, no
keyboard needed.

- It is Raspberry Pi OS Lite (64-bit) with one small program added. The program draws straight on the monitor.
- It **finds the computer by itself** on the network, or takes the one named in `vnc.txt` on the SD card.
- **Network cable or Wi-Fi.** The cable needs no settings. For Wi-Fi write its name, password and country into `vnc.txt`.
- **One image** for the 64-bit models, also for those without an Ethernet port, like the Raspberry Pi 3 Model A+: they need Wi-Fi.
- With no network, no server, or a server that restarts, it shows why it waits and its own address, and goes on by itself.

![The screen of the test computer on an emulated Raspberry Pi 4](https://raw.githubusercontent.com/wiki/Soul-Brews-Studio/rpi-vnc-boot/proof/pi4-picture.png)

This is the screen of an emulated Raspberry Pi 4 Model B: the test computer's picture, no pixel different.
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
4. Put the card, a monitor, and without Wi-Fi a network cable into the Pi, then the power. The screen stays black at first: about half a
   minute in the emulator, a real Pi was not measured. The first start writes to the card: leave the power on until the first picture or
   message. If the screen stays black after a power cut, write the card again.

[vnc.txt](image/boot/vnc.txt) explains each of its lines, and a mistake in it is shown on the screen.
[More about the settings](https://github.com/Soul-Brews-Studio/rpi-vnc-boot/wiki/Settings): which desktop a Mac shows, SSH, a panel that
shows how busy the Pi is (Ctrl+Alt+S), the messages of the start.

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

Needs Linux, docker, curl and Python 3. Nothing is installed; everything lands in `.work/`, which git ignores.
[just](https://just.systems) only makes the commands shorter.

```
just build     # download + check the sha256, make the tool container, make .work/out/rpi-vnc-boot.img
just up pi4    # an emulated Raspberry Pi 4 and a test computer; when its picture is there: a link to the Pi's screen
just up pi3a   # the same with a Raspberry Pi 3 Model A+
just rm        # stop it and throw its card away
just prove     # all cases again, on new cards
```

**The page behind that link asks for no password.** In a tailnet it opens for everybody in it: whoever opens it sees and controls what the
Pi shows. [How to let in one person only, Wi-Fi, other machines, a real computer behind the
Pi](https://github.com/Soul-Brews-Studio/rpi-vnc-boot/wiki/Try-it-in-the-emulator)

## Read the code

| | |
|---|---|
| [src/view.c](src/view.c) | **the viewer**: finds the server, connects, shows the picture, and begins again whenever that ends |
| [src/screen.c](src/screen.c), [scale.c](src/scale.c) | the monitor (DRM/KMS), and a picture that fits it |
| [src/input.c](src/input.c) | keyboard and mouse |
| [src/find.c](src/find.c), [net.c](src/net.c) | looks for servers on the network (mDNS); is there a cable, a Wi-Fi, an address |
| [src/setup.c](src/setup.c), [config.c](src/config.c), [wifi.c](src/wifi.c) | before the viewer starts: reads `vnc.txt`, makes the network's settings from it, joins the Wi-Fi |
| [image/](image/), [tools/make-image.sh](tools/make-image.sh) | what is added to Raspberry Pi OS, and how it gets into the image |
| [run](run), [prove](prove), [tools/](tools/) | the emulated Pi with its test computer, and the cases |

[How it works](https://github.com/Soul-Brews-Studio/rpi-vnc-boot/wiki/How-it-works), from the official image to the picture.
The same without Linux: [rpi-vnc-baremetal](https://github.com/Soul-Brews-Studio/rpi-vnc-baremetal).

## Licence

GPL-2.0-or-later. The parts of the image and where their source is: [LICENCES.md](LICENCES.md). Not a product of Raspberry Pi Ltd.
