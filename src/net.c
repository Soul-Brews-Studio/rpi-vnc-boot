// The wired network card, its cable and its address, straight from the kernel.
#include "vnc-boot.h"
#include <arpa/inet.h>
#include <dirent.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static bool there(const char *card, const char *what)
{
    char path[300];
    snprintf(path, sizeof path, "/sys/class/net/%s/%s", card, what);
    return access(path, F_OK) == 0;
}

static int value(const char *card, const char *what)   // -1 if it cannot be read, as with "carrier" of a card that is down
{
    char path[300];
    int v = -1;
    snprintf(path, sizeof path, "/sys/class/net/%s/%s", card, what);
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    if (fscanf(f, "%d", &v) != 1) v = -1;
    fclose(f);
    return v;
}

static bool address_of(const char *card, char *to, size_t size)
{
    struct ifaddrs *all;
    if (getifaddrs(&all)) return false;
    *to = 0;
    for (struct ifaddrs *a = all; a && !*to; a = a->ifa_next)
        if (a->ifa_addr && a->ifa_addr->sa_family == AF_INET && !strcmp(a->ifa_name, card))
            inet_ntop(AF_INET, &((struct sockaddr_in *)a->ifa_addr)->sin_addr, to, size);
    freeifaddrs(all);
    return *to;
}

void net_state(struct net *n)
{
    int best = -1;
    *n = (struct net){ 0 };
    DIR *d = opendir("/sys/class/net");
    if (!d) return;
    for (struct dirent *e; (e = readdir(d));) {
        const char *card = e->d_name;
        // type 1 is Ethernet; "device" means real hardware; Wi-Fi also says Ethernet, but has "phy80211"
        if (*card == '.' || strlen(card) >= sizeof n->card || value(card, "type") != 1 || !there(card, "device") ||
            there(card, "phy80211"))
            continue;
        struct net this = { .wired = true, .cable = value(card, "carrier") == 1, .index = if_nametoindex(card) };
        strcpy(this.card, card);
        address_of(card, this.address, sizeof this.address);
        int score = this.cable + (*this.address ? 2 : 0);
        if (score > best) best = score, *n = this;
    }
    closedir(d);
}
