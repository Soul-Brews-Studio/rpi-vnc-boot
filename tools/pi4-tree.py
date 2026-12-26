"""pi4-tree.py FILE.dtb: for QEMU's Raspberry Pi 4 only. It changes the device tree that QEMU gets, never the SD card.
QEMU has neither the network port nor the USB sockets of a Pi 4, but it has the older USB controller inside the chip, which a Pi 4
leaves switched off. Switched on, it takes a USB network card, a keyboard and a tablet."""
import ctypes, sys

fdt = ctypes.CDLL("libfdt.so.1")
old = open(sys.argv[1], "rb").read()
tree = ctypes.create_string_buffer(old, len(old) + 4096)
assert fdt.fdt_open_into(tree, tree, len(tree)) == 0
for path, name, value in (("/soc/usb@7e980000", "status", "okay"), ("/soc/usb@7e980000", "dr_mode", "host")):
    node = fdt.fdt_path_offset(tree, path.encode())
    if node < 0:
        sys.exit(f"this device tree has no {path}")
    assert fdt.fdt_setprop(tree, node, name.encode(), value.encode() + b"\0", len(value) + 1) == 0
open(sys.argv[1], "wb").write(tree.raw)
