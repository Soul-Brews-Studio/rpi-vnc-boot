#!/usr/bin/env bash
# What people may write into vnc.txt, and what must come out. Runs the program of the Pi itself, on qemu-aarch64.
set -uo pipefail
t=$(mktemp -d) failed=0
try() {   # NAME TEXT WANTED (a part of the output)
  printf '%b' "$2" > "$t/vnc.txt"
  got=$(qemu-aarch64 /work/build/arm64/vnc-boot check "$t/vnc.txt")
  if grep -qF -- "$3" <<< "$got"; then echo "ok $1"; else echo "FAILED $1: wanted \"$3\", got: $got"; failed=1; fi
}
cp /lab/image/boot/vnc.txt "$t/shipped"
try "the file as shipped" "$(sed 's/%/%%/g' "$t/shipped")" "server=find port=5900 view_only=no user= password= address=dhcp"
try "Windows line ends and a BOM" '\xef\xbb\xbfserver = 192.0.2.20\r\nport = 5901\r\n' "server=192.0.2.20 port=5901"
try "spaces and capitals" '  Server=mac.local  \n\tView_Only =  YES\n' "server=mac.local port=5900 view_only=yes"
try "the panel" 'stats = yes\n' "stats=yes desktop=no"
try "the desktop stays" 'Desktop = Yes\n' "stats=no desktop=yes"
try "neither yes nor no, for the desktop" 'desktop = 1\n' 'vnc.txt, line 1: desktop is yes or no'
try "neither yes nor no" 'stats = on\n' 'vnc.txt, line 1: stats is yes or no'
try "port behind the address" 'server = 192.0.2.20:5902\n' "server=192.0.2.20 port=5902"
try "IPv6 address" 'server = 2001:db8::20\n' "server=2001:db8::20 port=5900"
try "a name with spaces" "server = find Anna's Mac\n" "server=find Anna's Mac"
try "fixed address" 'address = 192.0.2.10/24\ngateway = 192.0.2.1\ndns=192.0.2.1' "address=192.0.2.10/24 gateway=192.0.2.1 dns=192.0.2.1"
try "a password with = and #" 'password = a=b#c\n' "password=set"
try "a value with = and #" 'user = a=b#c\n' "user=a=b#c "
try "typing error in a name" 'server = a\nsevrer = b\n' 'vnc.txt, line 2: there is no setting "sevrer"'
try "no equals sign" 'server 192.0.2.20\n' 'vnc.txt, line 1: a setting looks like'
try "address without /24" 'address = 192.0.2.10\n' 'vnc.txt, line 1: address is dhcp, or like'
try "wrong port" 'port = 59000000\n' 'vnc.txt, line 1: port is a number'
try "gateway without address" 'gateway = 192.0.2.1\n' 'gateway needs a fixed address'
try "Wi-Fi" 'wifi = Cafe "home"\nwifi_password = a b=c#d1\nwifi_country = th\n' 'wifi=Cafe "home" wifi_password=set wifi_country=TH'
try "Wi-Fi without a password" 'wifi = cafe\nwifi_country = DE\n' "wifi=cafe wifi_password= wifi_country=DE"
try "Wi-Fi without a country" 'wifi = cafe\n' 'wifi needs wifi_country too'
try "short Wi-Fi password" 'wifi_password = 1234567\n' 'vnc.txt, line 1: a Wi-Fi password has 8 to 63'
try "wrong country" 'wifi_country = 49\n' 'vnc.txt, line 1: wifi_country is two letters'
try "very long line" "server = $(printf 'x%.0s' {1..600})\n" 'the line is too long'
rm -r "$t"
got=$(qemu-aarch64 /work/build/arm64/vnc-boot check /nowhere)
grep -qF 'cannot read vnc.txt' <<< "$got" && echo "ok no file" || { echo "FAILED no file: $got"; failed=1; }
exit $failed
