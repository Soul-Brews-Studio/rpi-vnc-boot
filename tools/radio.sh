#!/bin/bash
# For the emulated Pi only, which has no Wi-Fi card: runs inside it as root, before our own services. The Pi's kernel has a driver that
# simulates radios. wlan0 stays, as the Wi-Fi card of the Pi. wlan1 becomes an access point in a room of its own (a network namespace),
# together with the network cable. So the only way from the Pi to the test computer is through the air, with real WPA2.
set -eu
{ read -r name; read -r password || true; } < /boot/firmware/wifi.txt
modprobe mac80211_hwsim radios=2
ip netns add room
for _ in $(seq 300); do [ -e /sys/class/net/eth0 ] && break; sleep 0.1; done
ip link set eth0 netns room
iw phy "$(cat /sys/class/net/wlan1/phy80211/name)" set netns name room
in_room() { ip netns exec room "$@"; }
in_room iw dev wlan1 set type __ap
in_room ip link add air type bridge
in_room ip link set eth0 master air
in_room ip link set wlan1 master air
in_room ip link set eth0 up
in_room ip link set air up
umask 077
{
  printf 'country=TH\nnetwork={\n mode=2\n frequency=2437\n ssid="%s"\n' "$name"
  if [ "$password" ]; then printf ' key_mgmt=WPA-PSK\n proto=RSN\n pairwise=CCMP\n%s\n}\n' "$(wpa_passphrase "$name" "$password" | grep '^[[:space:]]psk=')"
  else printf ' key_mgmt=NONE\n}\n'; fi
} > /run/room.conf
# The radio is still off here, as in a Pi: "vnc-boot setup" has to switch it on. The access point waits for that.
systemd-run --no-block --unit=room -p DefaultDependencies=no -p After=vnc-boot-net.service -p Restart=always -p RestartSec=1 \
  ip netns exec room wpa_supplicant -D nl80211 -i wlan1 -b air -c /run/room.conf
