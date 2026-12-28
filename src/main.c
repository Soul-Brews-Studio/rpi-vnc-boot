#include "vnc-boot.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_BOOTTIME, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

void say(const char *fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    flockfile(stderr);                                         // two threads, and each line stays in one piece
    fprintf(stderr, "[%7.1f] ", now());
    vfprintf(stderr, fmt, a);
    fputc('\n', stderr);
    funlockfile(stderr);
    va_end(a);
}

int main(int argc, char **argv)
{
    const char *what = argc > 1 ? argv[1] : "", *file = argc > 2 ? argv[2] : SETTINGS;
    struct config c;
    struct net n;
    struct found f[16];

    if (strcmp(what, "find") && strcmp(what, "wifi")) config_read(&c, file);
    if (!strcmp(what, "setup")) return setup(&c);
    if (!strcmp(what, "wifi")) return wifi();
    if (!strcmp(what, "view")) return view(&c);
    if (!strcmp(what, "start")) {
        if (!*c.start || *c.error) return view(&c);
        say("vnc.txt says start = %s", c.start);
        execl("/bin/sh", "sh", "-c", c.start, (char *)NULL);
        return 127;
    }
    if (!strcmp(what, "check")) {
        printf("server=%s port=%d view_only=%s user=%s password=%s address=%s gateway=%s dns=%s resolution=%s keyboard=%s stats=%s desktop=%s wifi=%s wifi_password=%s wifi_country=%s start=%s\n",
               c.server, c.port, c.view_only ? "yes" : "no", c.user, *c.password ? "set" : "", c.address, c.gateway, c.dns,
               c.resolution, c.keyboard, c.stats ? "yes" : "no", c.desktop ? "yes" : "no", c.wifi, *c.wifi_password ? "set" : "", c.wifi_country, c.start);
        if (*c.error) printf("%s\n", c.error);
        return *c.error ? 1 : 0;
    }
    if (!strcmp(what, "find")) {
        net_state(&n);
        int count = find_servers(f, 16, &n, 1200);
        for (int i = 0; i < count; i++) printf("%s:%d\t%s\n", f[i].host, f[i].port, f[i].name);
        return count ? 0 : 1;
    }
    fprintf(stderr,
            "vnc-boot start [FILE]   what the Pi runs: the \"start\" command of vnc.txt, or else the viewer\n"
            "vnc-boot view [FILE]    the viewer\n"
            "vnc-boot setup [FILE]   as root, before the network: settings for dhcpcd and Wi-Fi, SSH if there is a key\n"
            "vnc-boot wifi           as root: joins the Wi-Fi that setup found in vnc.txt\n"
            "vnc-boot check [FILE]   what it understands of vnc.txt\n"
            "vnc-boot find           VNC servers that announce themselves on this network\n");
    return 2;
}
