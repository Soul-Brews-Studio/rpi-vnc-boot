// Asks the local network "who has a VNC server?", the way macOS and Linux desktops announce theirs: mDNS service discovery
// (RFC 6762 and 6763), service type _rfb._tcp. A Mac answers when Screen Sharing is on.
//
// The answers come from the network and are not to be trusted: every length is checked against the end of the packet.
#include "vnc-boot.h"
#include <arpa/inet.h>
#include <errno.h>
#include <net/if.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <unistd.h>

#define SERVICE "_rfb._tcp.local"
enum { A = 1, PTR = 12, SRV = 33, SENDER = 1000 };              // SENDER is ours: who sent the SRV record of this host

struct record { int type, port; char name[256], to[256]; };    // to: PTR the service, SRV the host, A and SENDER an address
static struct record records[64];
static int count;

// A name in a packet, as text; a dot inside a label becomes "\.". Returns the place after it, or 0 if it is broken.
static size_t read_name(const uint8_t *p, size_t size, size_t at, char *to, size_t room)
{
    size_t after = 0, n = 0;
    for (int jumps = 0; at < size;) {
        int len = p[at];
        if (len >= 0xc0) {                                     // the rest stands elsewhere in the packet
            if (at + 2 > size || ++jumps > 16) return 0;
            if (!after) after = at + 2;
            at = (len & 0x3f) << 8 | p[at + 1];
            continue;
        }
        if (len > 63 || at + 1 + len > size) return 0;
        if (!len) {
            to[n ? n - 1 : 0] = 0;
            return after ? after : at + 1;
        }
        for (int i = 1; i <= len; i++) {
            if (n + 4 > room) return 0;
            if (p[at + i] == '.' || p[at + i] == '\\') to[n++] = '\\';
            to[n++] = p[at + i];
        }
        to[n++] = '.';
        at += 1 + len;
    }
    return 0;
}

static size_t write_name(uint8_t *p, const char *name)
{
    size_t at = 0, len_at = at++;
    for (; *name; name++) {
        if (*name == '.') p[len_at] = at - len_at - 1, len_at = at++;
        else p[at++] = *name == '\\' && name[1] ? *++name : *name;
    }
    p[len_at] = at - len_at - 1;
    p[at++] = 0;
    return at;
}

static void ask(int s, const char *name, int type)
{
    uint8_t q[300] = { 0, 0, 0, 0, 0, 1 };                      // one question
    size_t n = 12 + write_name(q + 12, name);
    q[n + 1] = type;
    q[n + 3] = 1;                                              // class IN
    struct sockaddr_in all = { .sin_family = AF_INET, .sin_port = htons(5353), .sin_addr.s_addr = inet_addr("224.0.0.251") };
    if (sendto(s, q, n + 4, 0, (struct sockaddr *)&all, sizeof all) < 0) say("cannot ask the network: %s", strerror(errno));
}

static const struct record *look(int type, const char *name)
{
    for (int i = 0; i < count; i++)
        if (records[i].type == type && !strcasecmp(records[i].name, name)) return &records[i];
    return NULL;
}

static void keep(struct record r)
{
    const struct record *old = look(r.type, r.name);
    if (count < 64 && !(old && !strcmp(old->to, r.to))) records[count++] = r;
}

static void answer(const uint8_t *p, size_t size, const char *sender)
{
    if (size < 12 || !(p[2] & 0x80)) return;
    int questions = p[4] << 8 | p[5], rest = (p[6] << 8 | p[7]) + (p[8] << 8 | p[9]) + (p[10] << 8 | p[11]);
    size_t at = 12;
    char skip[256];
    for (int i = 0; i < questions; i++) {
        if (!(at = read_name(p, size, at, skip, sizeof skip))) return;
        at += 4;
    }
    for (int i = 0; i < rest; i++) {
        struct record r = { 0 };
        if (!(at = read_name(p, size, at, r.name, sizeof r.name)) || at + 10 > size) return;
        r.type = p[at] << 8 | p[at + 1];
        size_t len = p[at + 8] << 8 | p[at + 9], data = at + 10;
        at = data + len;
        if (at > size) return;
        if (r.type == A && len == 4) inet_ntop(AF_INET, p + data, r.to, sizeof r.to);
        else if (r.type == PTR && !strcasecmp(r.name, SERVICE)) { if (!read_name(p, size, data, r.to, sizeof r.to)) return; }
        else if (r.type == SRV && len > 6) {
            r.port = p[data + 4] << 8 | p[data + 5];
            if (!read_name(p, size, data + 6, r.to, sizeof r.to)) return;
            // The address of the host may be left out for the asker to get. The sender of this answer is that host.
            struct record host = { .type = SENDER };
            strcpy(host.name, r.to);
            snprintf(host.to, sizeof host.to, "%s", sender);
            keep(host);
        } else continue;
        keep(r);
    }
}

static bool complete(void)                                     // at least one server with all we need to know
{
    for (int i = 0; i < count; i++) {
        const struct record *srv = records[i].type == PTR ? look(SRV, records[i].to) : NULL;
        if (srv && (look(A, srv->to) || look(SENDER, srv->to))) return true;
    }
    return false;
}

void plain(char *text)
{
    for (uint8_t *t = (uint8_t *)text; *t; t++) {
        const bool two = *t == 0xc2 && t[1] >= 0x80 && t[1] < 0xa0;                    // the younger half of them has two bytes in UTF-8
        if (two) *t++ = ' ';
        if (two || *t < ' ' || *t == 0x7f) *t = ' ';
    }
}

static int by_name(const void *a, const void *b) { return strcasecmp(((struct found *)a)->name, ((struct found *)b)->name); }

int find_servers(struct found *list, int max, const struct net *n, int ms)
{
    int s = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0), ttl = 255, found = 0;
    if (s < 0) return 0;
    count = 0;
    struct ip_mreqn card = { .imr_ifindex = n->index };        // works without a default route too
    setsockopt(s, IPPROTO_IP, IP_MULTICAST_IF, &card, sizeof card);
    setsockopt(s, IPPROTO_IP, IP_MULTICAST_TTL, &ttl, sizeof ttl);
    ask(s, SERVICE, PTR);
    double end = now() + ms / 1000.0;
    for (double left; (left = end - now()) > 0;) {             // ends 0.4 s after the last news, if there is a server
        struct pollfd p = { .fd = s, .events = POLLIN };
        if (poll(&p, 1, (int)(left * 1000) + 1) <= 0) continue;
        uint8_t packet[9000];
        struct sockaddr_in from;
        socklen_t from_size = sizeof from;
        ssize_t got = recvfrom(s, packet, sizeof packet, 0, (struct sockaddr *)&from, &from_size);
        if (got <= 0) continue;
        int before = count;
        answer(packet, got, inet_ntoa(from.sin_addr));
        for (int i = before; i < count; i++)
            if (records[i].type == PTR && !look(SRV, records[i].to)) ask(s, records[i].to, SRV);
        if (count > before && complete() && end > now() + 0.4) end = now() + 0.4;
    }
    close(s);
    for (int i = 0; i < count && found < max; i++) {
        if (records[i].type != PTR) continue;
        const struct record *srv = look(SRV, records[i].to), *a = srv ? look(A, srv->to) : NULL;
        if (srv && !a) a = look(SENDER, srv->to);
        if (!a || !srv->port) continue;
        struct found *f = &list[found++];
        // "Anna's Mac._rfb._tcp.local" -> "Anna's Mac"
        size_t k = 0, name = strlen(records[i].to), tail = strlen("." SERVICE);
        name = name > tail ? name - tail : name;
        for (size_t j = 0; j < name && k + 1 < sizeof f->name; j++) {
            if (records[i].to[j] == '\\' && j + 1 < name) j++;
            f->name[k++] = records[i].to[j];
        }
        f->name[k] = 0;
        plain(f->name);
        snprintf(f->host, sizeof f->host, "%s", a->to);
        f->port = srv->port;
    }
    qsort(list, found, sizeof *list, by_name);                 // the same choice every time
    return found;
}
