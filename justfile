# rpi-vnc-boot: a Raspberry Pi that is only a screen.
# Every recipe is a line around ./build, ./run or ./prove. Without just (https://just.systems), call those.

set positional-arguments

# what there is
default:
    @just --list --unsorted

# the image, from the download to .work/out/rpi-vnc-boot.img (or one step: fetch, tools, image, clean)
build *step:
    ./build "$@"

# a new emulated Pi, until the remote picture is on its screen; then a link to it (how: pi4, pi3a, wifi, virt, log)
up *how:
    ./run up "$@"
    @./run view

# a link to its screen, with keyboard and mouse: in your tailnet if this computer is in one (or --local, --window)
view *where:
    ./run view "$@"

# what runs
ps:
    ./run ps

# its screen against the remote one, pixel by pixel
check:
    ./run check

# its screen as a picture
shot file="shown.png":
    ./run shot "$@"

# its log, or only the lines with a word
log *word:
    ./run log "$@"

# the test computer: desktop, clock, stop, start, freeze, thaw, hostile, real HOST
server +what:
    ./run server "$@"

# pull the plug, or put it back: off, on, on log
power +what:
    ./run power "$@"

# the network cable: out, in
cable what:
    ./run cable "$@"

# change vnc.txt on its card while the power is off: just set "view_only = yes"
set +settings:
    ./run set "$@"

# the card in a web page, .work/web-out/ (or one step: emulator, pi, page, serve, test)
web *step:
    web/build "$@"

# stop it and throw its card away
rm:
    ./run rm

# the viewer on this computer: its parts, and all of it with a played monitor, mouse and network (or only some: just test desktop words)
test *parts:
    ./build test "$@"

# every case again, on new cards; writes .work/proof/ (or only some parts: just prove pi4 wifi)
prove *parts:
    ./prove "$@"

# the image compressed, with its sha256, to give away: .work/out/rpi-vnc-boot-NAME.img.xz
pack name=`date +%Y-%m-%d`:
    cd "${RPI_VNC_WORK:-.work}/out" && nice xz -T0 -6 -c rpi-vnc-boot.img > "rpi-vnc-boot-$1.img.xz" && xz -t "rpi-vnc-boot-$1.img.xz"
    cd "${RPI_VNC_WORK:-.work}/out" && sha256sum "rpi-vnc-boot-$1.img.xz" | tee "rpi-vnc-boot-$1.img.xz.sha256"
