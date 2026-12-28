// The network card we use, wired or Wi-Fi, its connection and its address, straight from the kernel.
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

static bool says(const char *card, const char *what, const char *word)
{
    char path[300], is[16] = "";
    snprintf(path, sizeof path, "/sys/class/net/%s/%s", card, what);
    FILE *f = fopen(path, "r");
    if (!f) return false;
    if (fscanf(f, "%15s", is) != 1) *is = 0;                   // "carrier" of a card that is off cannot be read
    fclose(f);
    return !strcmp(is, word);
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

bool net_still_ours(int sock)
{
    struct sockaddr_in me;
    socklen_t size = sizeof me;
    struct ifaddrs *all;
    if (getsockname(sock, (struct sockaddr *)&me, &size) || me.sin_family != AF_INET || getifaddrs(&all)) return true;
    bool found = false;
    for (struct ifaddrs *a = all; a; a = a->ifa_next)
        found |= a->ifa_addr && a->ifa_addr->sa_family == AF_INET && ((struct sockaddr_in *)a->ifa_addr)->sin_addr.s_addr == me.sin_addr.s_addr;
    freeifaddrs(all);
    return found;
}

void net_state(struct net *n)
{
    int best = -1;
    bool wired = false, radio = false;
    *n = (struct net){ 0 };
    DIR *d = opendir("/sys/class/net");
    if (!d) return;
    for (struct dirent *e; (e = readdir(d));) {
        const char *card = e->d_name;
        // type 1 is Ethernet; "device" means real hardware; Wi-Fi also says Ethernet, but has "phy80211"
        if (*card == '.' || strlen(card) >= sizeof n->card || !says(card, "type", "1") || !there(card, "device")) continue;
        bool wifi = there(card, "phy80211");
        radio |= wifi;
        wired |= !wifi;
        // A Wi-Fi card has a "carrier" while its password is still being checked. It is "up" when that was right.
        bool in = wifi ? says(card, "operstate", "up") : says(card, "carrier", "1");
        struct net this = { .wifi = wifi, .cable = in, .off = says(card, "carrier", ""), .index = if_nametoindex(card) };
        strcpy(this.card, card);
        address_of(card, this.address, sizeof this.address);
        int score = 2 * (this.cable + (*this.address ? 2 : 0)) + !wifi;   // both work: the cable
        if (score > best) best = score, *n = this;
    }
    closedir(d);
    n->wired = wired;
    n->radio = radio;
}
