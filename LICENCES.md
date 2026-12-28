# Licences

The files of this project are under the GNU General Public License, version 2 or (at your option) any later version: see
[LICENSE](https://github.com/Soul-Brews-Studio/rpi-vnc-boot/blob/main/LICENSE).

**The finished viewer, `/opt/vnc-boot/vnc-boot`, is under version 3 or any later version**, because the desktop in it is. That text is
`/usr/share/common-licenses/GPL-3` on the card, and https://www.gnu.org/licenses/gpl-3.0.txt.

The image is a changed copy of Raspberry Pi OS Lite. This is not a product of Raspberry Pi Ltd and is not endorsed by them;
"Raspberry Pi" is their trademark.

| In the viewer | Licence | Source |
|---|---|---|
| network, monitor, keyboard, mouse | GPL-2.0-or-later | https://github.com/Soul-Brews-Studio/rpi-vnc-boot |
| the desktop, Cat Lab OS | GPL-3.0-or-later | https://github.com/Soul-Brews-Studio/rpi-vnc-baremetal: `desk.c`, `shell.c`, `paint.c`, `shapes.c`, `cat.c` and `text.c` of its `src/core`, with their headers, not changed. `build` names the commit |
| its letters: Inter 4.1, regular and semibold | SIL Open Font License 1.1: `/opt/vnc-boot/LICENCE-font.txt` on the card | https://github.com/rsms/inter |
| the large pictures of the kitten | GPL-3.0-or-later, as far as anybody can own them: they are AI-generated | `src/art` of rpi-vnc-baremetal |
| the sitting kitten in ink | the logo of Cat Lab, our own, drawn again by AI: it may be passed on with this program under GPL-3.0-or-later; as a sign it stands for Cat Lab. Also what the kernel shows first: `catlab.tga` in the initramfs | `src/art/catlab-ink.png` of rpi-vnc-baremetal |

| Beside it | Licence | Source |
|---|---|---|
| the services, the settings | GPL-2.0-or-later | https://github.com/Soul-Brews-Studio/rpi-vnc-boot |
| LibVNCClient 0.9.15 | GPL-2.0-or-later | Debian `libvncserver` 0.9.15+dfsg-1+deb13u2 |
| LZO 2.10 | GPL-2.0-or-later | Debian `lzo2` 2.10-3 |
| libxkbcommon 1.7.0 | MIT and similar | Debian `libxkbcommon` 1.7.0-2 |
| everything else | each package's own, in `/usr/share/doc/*/copyright` on the card | Raspberry Pi OS, https://www.raspberrypi.com/software/operating-systems/ |

The source packages of the three libraries belong beside every release of the image.
