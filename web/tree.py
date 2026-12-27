"""tree.py FILE.dtb: what the firmware of a real Pi writes into the device tree, and the page's emulated Pi 4 needs: the address of its network port."""
import ctypes, sys

fdt = ctypes.CDLL("libfdt.so.1")
old = open(sys.argv[1], "rb").read()
tree = ctypes.create_string_buffer(old, len(old) + 4096)
assert fdt.fdt_open_into(tree, tree, len(tree)) == 0
port = fdt.fdt_path_offset(tree, b"ethernet0")               # an alias, for the longer name
assert port >= 0, "this device tree has no ethernet0"
assert fdt.fdt_setprop(tree, port, b"local-mac-address", bytes.fromhex("00005e005301"), 6) == 0
assert fdt.fdt_pack(tree) == 0
open(sys.argv[1], "wb").write(tree.raw[:int.from_bytes(tree.raw[4:8], "big")])
