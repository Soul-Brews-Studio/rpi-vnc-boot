// Plays the hardware for try.py: the questions that the viewer asks Linux about a monitor, keyboards, mice and the network. It runs in a
// container of its own, where /dev/fb0 is a file and /dev/input/event* are named pipes; small files in /t say the rest.
#include "../../src/vnc-boot.h"
#include <errno.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <linux/kd.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

int __real_ioctl(int fd, unsigned long question, ...);

static void on(unsigned char *bits, int n) { bits[n / 8] |= 1 << n % 8; }

static int fb(unsigned long question, void *answer)            // "monitor": 1280x720x32 16: size, bits, where red is
{
    struct fb_var_screeninfo mode = { 0 };
    FILE *f = fopen("/t/monitor", "r");
    unsigned red = 16;
    if (!f || fscanf(f, "%ux%ux%u %u", &mode.xres, &mode.yres, &mode.bits_per_pixel, &red) < 3) return f ? fclose(f) : 0, errno = ENODEV, -1;
    fclose(f);
    mode.xres_virtual = mode.xres, mode.yres_virtual = mode.yres;
    const int bits = mode.bits_per_pixel == 16 ? 5 : 8;
    mode.red = (struct fb_bitfield){ red, bits, 0 }, mode.green = (struct fb_bitfield){ bits, bits == 5 ? 6 : 8, 0 };
    mode.blue = (struct fb_bitfield){ red ? 0 : 16, bits, 0 };
    if (question == FBIOGET_VSCREENINFO) memcpy(answer, &mode, sizeof mode);
    if (question == FBIOGET_FSCREENINFO) {
        struct fb_fix_screeninfo *fix = answer;
        memset(fix, 0, sizeof *fix);
        strcpy(fix->id, "played");
        fix->line_length = mode.xres * mode.bits_per_pixel / 8 + 64;
        fix->smem_len = fix->line_length * mode.yres;
        fix->type = FB_TYPE_PACKED_PIXELS, fix->visual = FB_VISUAL_TRUECOLOR;
    }
    return 0;
}

static int device(const char *name, unsigned long question, unsigned char *answer)     // event0: keyboard, 1: tablet, 2: mouse
{
    const int size = _IOC_SIZE(question), n = _IOC_NR(question), what = strstr(name, "/event")[6] - '0';
    if (question == EVIOCGRAB) return 0;
    memset(answer, 0, size);
    if (n == _IOC_NR(EVIOCGNAME(0))) return snprintf((char *)answer, size, "%s", (const char *[]){ "Keys", "Tablet", "Mouse" }[what]);
    if (n == _IOC_NR(EVIOCGBIT(0, 0))) on(answer, EV_KEY), on(answer, what == 1 ? EV_ABS : what == 2 ? EV_REL : EV_REP);
    if (n == _IOC_NR(EVIOCGBIT(EV_KEY, 0))) {
        if (!what) for (int k = 1; k < 127; k++) on(answer, k);
        else on(answer, BTN_LEFT), on(answer, BTN_RIGHT), on(answer, BTN_MIDDLE);
    } else if (n == _IOC_NR(EVIOCGBIT(EV_ABS, 0)) && what == 1) {
        on(answer, ABS_X), on(answer, ABS_Y);
    } else if (n == _IOC_NR(EVIOCGBIT(EV_REL, 0)) && what == 2) {
        on(answer, REL_X), on(answer, REL_Y), on(answer, REL_WHEEL);
    } else if (n == _IOC_NR(EVIOCGABS(ABS_X)) || n == _IOC_NR(EVIOCGABS(ABS_Y))) {
        ((struct input_absinfo *)answer)->maximum = 32767;
    }
    return 0;
}

int __wrap_ioctl(int fd, unsigned long question, ...)
{
    va_list a;
    va_start(a, question);
    void *answer = va_arg(a, void *);
    va_end(a);
    char link[64], name[200] = "";
    question &= 0xffffffff;
    snprintf(link, sizeof link, "/proc/self/fd/%d", fd);
    if (readlink(link, name, sizeof name - 1) < 0) return -1;
    if (question == KDSETMODE || question == KDSKBMODE) return 0;
    if (!strcmp(name, "/dev/fb0")) return fb(question, answer);
    if (strstr(name, "/event")) return device(name, question, answer);
    return __real_ioctl(fd, question, answer);
}

// "slow": how many seconds a small processor needs to draw all of the desktop
void __real_screen_show(struct screen *s, int x, int y, int w, int h);
void __wrap_screen_show(struct screen *s, int x, int y, int w, int h)
{
    double seconds = 0;
    FILE *f = w == s->w && h == s->h ? fopen("/t/slow", "r") : NULL;
    if (f) {
        if (fscanf(f, "%lf", &seconds) != 1) seconds = 0;
        fclose(f);
    }
    if (seconds > 0) poll(NULL, 0, seconds * 1000);
    __real_screen_show(s, x, y, w, h);
}

// "net": wired radio wifi cable address, like 1 1 0 1 127.0.0.1 or 0 1 1 0 -. A cable of -1: the port is still off
void __wrap_net_state(struct net *n)
{
    int wired = 0, radio = 0, wifi = 0, cable = 0;
    char address[46] = "-";
    FILE *f = fopen("/t/net", "r");
    if (f) {
        if (fscanf(f, "%d %d %d %d %45s", &wired, &radio, &wifi, &cable, address) != 5) wired = 0;
        fclose(f);
    }
    *n = (struct net){ .wired = wired, .radio = radio, .wifi = wifi, .cable = cable > 0, .off = cable < 0, .index = 1 };
    if (wired || radio) strcpy(n->card, wifi ? "wlan0" : "eth0");
    if (strcmp(address, "-")) strcpy(n->address, address);
}
bool __wrap_net_still_ours(int sock) { (void)sock; return true; }

// "servers": on each line port, address and name of one that announces itself
int __wrap_find_servers(struct found *list, int max, const struct net *n, int ms)
{
    (void)n;
    poll(NULL, 0, ms);
    int count = 0;
    FILE *f = fopen("/t/servers", "r");
    for (; f && count < max; count++) {
        struct found one = { 0 };
        if (fscanf(f, "%d %45s %63[^\n]", &one.port, one.host, one.name) != 3) break;
        list[count] = one;
    }
    if (f) fclose(f);
    return count;
}
