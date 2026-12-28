// Reads vnc.txt. People edit it on Windows, macOS and Linux, so line ends, a BOM and stray spaces do not matter. Anything
// else that makes no sense is an error with a line number, and the Pi shows it instead of guessing.
#include "vnc-boot.h"
#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static void wrong(struct config *c, int line, const char *fmt, ...)
{
    if (*c->error) return;
    int n = line ? snprintf(c->error, sizeof c->error, "vnc.txt, line %d: ", line) : 0;
    va_list a;
    va_start(a, fmt);
    vsnprintf(c->error + n, sizeof c->error - n, fmt, a);
    va_end(a);
}

static char *trim(char *s)
{
    while (*s == ' ' || *s == '\t') s++;
    size_t n = strlen(s);
    while (n && strchr(" \t\r\n", s[n - 1])) s[--n] = 0;
    return s;
}

static bool number(const char *s, long low, long high, long *to)
{
    char *end;
    *to = strtol(s, &end, 10);
    return *s && !*end && *to >= low && *to <= high;
}

static bool is_address(const char *s)
{
    struct in_addr a;
    return inet_pton(AF_INET, s, &a) == 1;
}

static bool is_network(const char *s)   // 192.0.2.10/24
{
    char a[64];
    long bits;
    snprintf(a, sizeof a, "%s", s);
    char *slash = strchr(a, '/');
    if (!slash) return false;
    *slash = 0;
    return is_address(a) && number(slash + 1, 1, 32, &bits);
}

static bool set(struct config *c, int line, const char *name, const char *value)
{
    const struct { const char *name; char *to; size_t size; } texts[] = {
        { "server", c->server, sizeof c->server },             { "user", c->user, sizeof c->user },
        { "password", c->password, sizeof c->password },       { "address", c->address, sizeof c->address },
        { "gateway", c->gateway, sizeof c->gateway },          { "dns", c->dns, sizeof c->dns },
        { "resolution", c->resolution, sizeof c->resolution }, { "keyboard", c->keyboard, sizeof c->keyboard },
        { "start", c->start, sizeof c->start },                { "wifi", c->wifi, sizeof c->wifi },
        { "wifi_password", c->wifi_password, sizeof c->wifi_password },
        { "wifi_country", c->wifi_country, sizeof c->wifi_country },
    };
    long n;
    int w, h;
    char rest;

    if (!strcasecmp(name, "port")) {
        if (!*value) return true;
        if (!number(value, 1, 65535, &n)) return wrong(c, line, "port is a number, usually 5900"), false;
        c->port = n;
        return true;
    }
    const struct { const char *name; bool *to; } switches[] = { { "view_only", &c->view_only }, { "stats", &c->stats }, { "desktop", &c->desktop } };
    for (size_t i = 0; i < sizeof switches / sizeof *switches; i++) {
        if (strcasecmp(name, switches[i].name)) continue;
        if (!strcasecmp(value, "yes")) *switches[i].to = true;
        else if (!strcasecmp(value, "no") || !*value) *switches[i].to = false;
        else return wrong(c, line, "%s is yes or no", name), false;
        return true;
    }
    for (size_t i = 0; i < sizeof texts / sizeof *texts; i++) {
        if (strcasecmp(name, texts[i].name)) continue;
        if (!*value) return true;                              // left empty: the default stays
        if (strlen(value) >= texts[i].size) return wrong(c, line, "%s is too long", name), false;
        strcpy(texts[i].to, value);
        if (texts[i].to == c->wifi_password && (n = strlen(value)) != 64 && n < 8)
            return wrong(c, line, "a Wi-Fi password has 8 to 63 characters"), false;
        if (texts[i].to == c->wifi_password && n == 64 && strspn(value, "0123456789abcdefABCDEF") != 64)
            return wrong(c, line, "a Wi-Fi password has 8 to 63 characters"), false;
        if (texts[i].to == c->wifi_country) {
            for (char *p = c->wifi_country; *p; p++) *p = toupper((unsigned char)*p);
            if (strlen(value) != 2 || strspn(c->wifi_country, "ABCDEFGHIJKLMNOPQRSTUVWXYZ") != 2)
                return wrong(c, line, "wifi_country is two letters, like TH or DE"), false;
        }
        if (texts[i].to == c->address && strcasecmp(value, "dhcp") && !is_network(value))
            return wrong(c, line, "address is dhcp, or like 192.0.2.10/24"), false;
        if (texts[i].to == c->gateway && !is_address(value))
            return wrong(c, line, "gateway is an address like 192.0.2.1"), false;
        if (texts[i].to == c->dns && !is_address(value))
            return wrong(c, line, "dns is an address like 192.0.2.1"), false;
        if (texts[i].to == c->resolution && sscanf(value, "%dx%d%c", &w, &h, &rest) != 2)
            return wrong(c, line, "resolution is like 1920x1080"), false;
        return true;
    }
    return wrong(c, line, "there is no setting \"%.40s\"", name), false;
}

void config_read(struct config *c, const char *path)
{
    *c = (struct config){ .server = "find", .port = 5900, .address = "dhcp", .keyboard = "us" };
    FILE *f = fopen(path, "r");
    if (!f) {
        wrong(c, 0, "cannot read vnc.txt: %s", strerror(errno));
        return;
    }
    char line[512];
    for (int n = 1; fgets(line, sizeof line, f); n++) {
        if (!strchr(line, '\n') && !feof(f)) {
            wrong(c, n, "the line is too long");
            break;
        }
        char *s = trim(n == 1 && !strncmp(line, "\xef\xbb\xbf", 3) ? line + 3 : line);
        if (!*s || *s == '#') continue;
        char *eq = strchr(s, '=');
        if (!eq) {
            wrong(c, n, "a setting looks like \"name = value\"");
            continue;
        }
        *eq = 0;
        set(c, n, trim(s), trim(eq + 1));
    }
    fclose(f);

    // "10.0.0.5:5901" is what many people write; an IPv6 address has more than one colon
    char *colon = strchr(c->server, ':');
    long port;
    if (colon && !strchr(colon + 1, ':')) {
        *colon = 0;
        if (number(colon + 1, 1, 65535, &port)) c->port = port;
        else wrong(c, 0, "vnc.txt: server is a name or an address, like 192.0.2.20 or 192.0.2.20:5901");
    }
    if (*c->wifi && !*c->wifi_country)
        wrong(c, 0, "vnc.txt: wifi needs wifi_country too, like TH: each country has its own radio rules");
    if (*c->gateway && !strcasecmp(c->address, "dhcp"))
        wrong(c, 0, "vnc.txt: gateway needs a fixed address, but address is dhcp");
}
