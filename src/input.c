// Keyboards, mice and touchscreens, read from the kernel and taken away from the text console. The keyboard layout comes from
// libxkbcommon, so "keyboard = us,th" works as on a desktop.
#include "vnc-boot.h"
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <xkbcommon/xkbcommon.h>

#define MAX 32

static struct device {                                         // devices[n] is /dev/input/event<n>; fd 0: closed
    int fd, x0, x1, y0, y1;
    bool points, absolute, lost;                               // it moves a pointer, or it puts it at a place; the kernel had to drop events
    unsigned long down[KEY_CNT / (8 * sizeof(long)) + 1];
} devices[MAX];
static struct input_events on;
static struct xkb_state *keys;
static uint32_t pressed[KEY_CNT];                              // what was sent for a key, so that its release is the same symbol
static int width = 1, height = 1, px, py, buttons, told;       // told: the buttons that the program knows of
static int muted;                                              // buttons that are down, and count for nobody
static double quiet;                                           // until then nothing that goes down counts
static bool pointer;                                           // somebody has moved it, and it was not unplugged since

static bool has(const unsigned long *bits, int n) { return bits[n / (8 * sizeof *bits)] >> n % (8 * sizeof *bits) & 1; }

int input_init(const char *layout, struct input_events ev)
{
    on = ev;
    struct xkb_context *c = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    // Two layouts change places with Alt+Shift
    struct xkb_rule_names names = { .rules = "evdev", .model = "pc105", .layout = layout,
                                    .options = strchr(layout, ',') ? "grp:alt_shift_toggle" : "" };
    struct xkb_keymap *map = c ? xkb_keymap_new_from_names(c, &names, XKB_KEYMAP_COMPILE_NO_FLAGS) : NULL;
    if (!map) return -1;
    keys = xkb_state_new(map);
    return keys ? 0 : -1;
}

static void range(struct device *d, int code, int multi, int *low, int *high)
{
    struct input_absinfo a;
    if (ioctl(d->fd, EVIOCGABS(code), &a) && ioctl(d->fd, EVIOCGABS(multi), &a)) return;
    *low = a.minimum;
    *high = a.maximum;
}

void input_scan(int w, int h)
{
    if (w != width || h != height) width = w, height = h, px = w / 2, py = h / 2, pointer = false;
    for (int n = 0; n < MAX; n++) {
        struct device *d = &devices[n];
        if (d->fd) continue;
        char path[32], name[64] = "?";
        unsigned long types[1] = { 0 }, abs[ABS_CNT / (8 * sizeof(long)) + 1] = { 0 };
        snprintf(path, sizeof path, "/dev/input/event%d", n);
        int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd <= 0) continue;
        struct input_id id = { 0 };
        if (!ioctl(fd, EVIOCGID, &id) && id.bustype == BUS_HOST) {     // the power button of a Pi 5: it stays with the system
            close(fd);
            continue;
        }
        *d = (struct device){ .fd = fd };
        ioctl(fd, EVIOCGBIT(0, sizeof types), types);
        ioctl(fd, EVIOCGBIT(EV_ABS, sizeof abs), abs);
        ioctl(fd, EVIOCGNAME(sizeof name), name);
        d->absolute = has(types, EV_ABS) && (has(abs, ABS_X) || has(abs, ABS_MT_POSITION_X));
        if (d->absolute) {
            range(d, ABS_X, ABS_MT_POSITION_X, &d->x0, &d->x1);
            range(d, ABS_Y, ABS_MT_POSITION_Y, &d->y0, &d->y1);
        }
        d->points = d->absolute || has(types, EV_REL);
        if (ioctl(fd, EVIOCGRAB, 1)) say("cannot take %s for this program alone: %s", name, strerror(errno));
        say("input: %s%s", name, d->absolute ? " (points at a place)" : "");
    }
}

int input_poll(struct pollfd *p, int max)
{
    int n = 0;
    for (int i = 0; i < MAX && n < max; i++)
        if (devices[i].fd) p[n++] = (struct pollfd){ .fd = devices[i].fd, .events = POLLIN };
    return n;
}

bool input_pointer(int *x, int *y)
{
    *x = px, *y = py;
    return pointer;
}

static bool modifier(uint32_t symbol) { return (symbol >= XKB_KEY_Shift_L && symbol <= XKB_KEY_Hyper_R) || symbol == XKB_KEY_ISO_Level3_Shift; }

void input_let_go(void)
{
    muted = buttons;
    for (int c = 0; c < KEY_CNT; c++) {
        const uint32_t symbol = pressed[c];
        if (!modifier(symbol)) pressed[c] = 0;                 // when the finger goes up later, that is no news for anybody
        if (symbol) on.key(on.ctx, symbol, false);
    }
}

void input_go_on(double seconds)
{
    quiet = now() + seconds;
    for (int c = 0; c < KEY_CNT; c++)
        if (pressed[c]) on.key(on.ctx, pressed[c], true);
}

static void point(int down)
{
    told = down;
    on.pointer(on.ctx, px, py, down & ~muted);
}

static bool held(const char *modifier) { return xkb_state_mod_name_is_active(keys, modifier, XKB_STATE_MODS_EFFECTIVE) > 0; }

static void key(int code, int value)                           // value: 0 up, 1 down, 2 still down (repeat)
{
    int button = code == BTN_LEFT || code == BTN_TOUCH ? 1 : code == BTN_MIDDLE ? 2 : code == BTN_RIGHT ? 4 : 0;
    if (button) {
        if (value && now() < quiet) muted |= button;
        buttons = value ? buttons | button : buttons & ~button;
        muted &= buttons;
        return;                                                // sent with the position, at the end of the report
    }
    if (code >= KEY_CNT || (code >= BTN_MISC && code < KEY_OK)) return;
    const bool ours = value == 1 && (code == KEY_S || code == KEY_D) && held(XKB_MOD_NAME_CTRL) && held(XKB_MOD_NAME_ALT);
    if (ours) (code == KEY_S ? on.stats : on.desk)(on.ctx);
    else if (value == 1) pressed[code] = xkb_state_key_get_one_sym(keys, code + 8);
    if (value == 1 && now() < quiet && !modifier(pressed[code])) pressed[code] = 0;
    if (pressed[code]) on.key(on.ctx, pressed[code], value != 0);
    if (value == 0) pressed[code] = 0;
    if (value != 2) xkb_state_update_key(keys, code + 8, value ? XKB_KEY_DOWN : XKB_KEY_UP);
}

static void wheel(int steps, int forward, int back)            // VNC knows a wheel as buttons 4 to 7
{
    for (; steps && now() >= quiet; steps += steps > 0 ? -1 : 1) {
        int b = steps > 0 ? forward : back;
        pointer = true;
        point(buttons | b);
        point(buttons);
    }
}

static int place(int v, int low, int high, int size)           // to the nearest pixel
{
    return high > low ? (int)(((long)(v - low) * (size - 1) + (high - low) / 2) / (high - low)) : 0;
}

static void event(struct device *d, const struct input_event *e, bool *moved);

static void let_go(struct device *d, bool *moved)              // the kernel lost events, or the device is gone: what is still down?
{
    unsigned long is[KEY_CNT / (8 * sizeof(long)) + 1] = { 0 };
    ioctl(d->fd, EVIOCGKEY(sizeof is), is);
    for (int c = 0; c < KEY_CNT; c++)
        if (has(d->down, c) && !has(is, c)) event(d, &(struct input_event){ .type = EV_KEY, .code = c }, moved);
}

static void event(struct device *d, const struct input_event *e, bool *moved)
{
    if (e->type == EV_SYN && e->code == SYN_DROPPED) d->lost = true;
    if (d->lost && (e->type != EV_SYN || e->code != SYN_REPORT)) return;
    if (d->lost) {
        d->lost = false;
        let_go(d, moved);
    }
    if (e->type == EV_KEY && e->code < KEY_CNT) {
        unsigned long bit = 1ul << e->code % (8 * sizeof(long)), *w = &d->down[e->code / (8 * sizeof(long))];
        *w = e->value ? *w | bit : *w & ~bit;
    }
    if (e->type == EV_KEY) {
        key(e->code, e->value);
        *moved = *moved || e->code >= BTN_MISC;
    } else if (e->type == EV_REL) {
        if (e->code == REL_X) px += e->value, *moved = true;
        if (e->code == REL_Y) py += e->value, *moved = true;
        if (e->code == REL_WHEEL) wheel(e->value, 8, 16);
        if (e->code == REL_HWHEEL) wheel(e->value, 64, 32);
        px = px < 0 ? 0 : px >= width ? width - 1 : px;
        py = py < 0 ? 0 : py >= height ? height - 1 : py;
    } else if (e->type == EV_ABS && d->absolute) {
        if (e->code == ABS_X || e->code == ABS_MT_POSITION_X) px = place(e->value, d->x0, d->x1, width), *moved = true;
        if (e->code == ABS_Y || e->code == ABS_MT_POSITION_Y) py = place(e->value, d->y0, d->y1, height), *moved = true;
    } else if (e->type == EV_SYN && *moved) {
        pointer = true;
        if (buttons == told) return;                           // a mouse may say a thousand times in a second that it moves: only the last one counts
        point(buttons);
        *moved = false;
    }
}

void input_read(const struct pollfd *p, int count)
{
    for (int i = 0; i < count; i++) {
        if (!p[i].revents) continue;
        for (int n = 0; n < MAX; n++) {
            struct device *d = &devices[n];
            if (!d->fd || d->fd != p[i].fd) continue;
            struct input_event e[64];
            bool moved = false;
            ssize_t got;
            while ((got = read(d->fd, e, sizeof e)) > 0)
                for (size_t k = 0; k < got / sizeof *e; k++) event(d, &e[k], &moved);
            const bool gone = got == 0 || errno != EAGAIN;     // unplugged
            if (gone && d->points) pointer = false;            // before its buttons go up: nobody has let go of them, so that is no click
            if (gone) let_go(d, &moved);
            if (moved) point(buttons);
            if (gone) close(d->fd), d->fd = 0;
        }
    }
}
