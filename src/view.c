// The viewer. One loop: once a second it looks at the monitor, the input devices, the cable and the server; in between it
// draws what the server sends. Whatever breaks, it goes back to the waiting screen and tries again. It never gives up.
#include "vnc-boot.h"
#include <arpa/inet.h>
#include <ctype.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <gcrypt.h>
#include <linux/kd.h>
#include <malloc.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <rfb/rfbclient.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

static const struct config *conf;
static struct screen screen = { .fd = -1 };
static struct scale scale;
static int left, top;                                          // of the picture on the monitor
static rfbClient *vnc;                                         // NULL: no connection
static uint32_t *picture;                                      // the server's screen as it sent it
static char server[160], reason[200], library[200];            // whom we show, why we do not, the last word of libvncclient
static char told[500];                                         // what the waiting screen said last
static double heard, asked, retry, since;                      // the server's last sign of life, our question for one, next try
static bool drawn, wants_password;                             // drawn: the picture is on the monitor, no longer the message
static bool stats;                                             // the panel is on
static long missing;                                           // pixels the first picture still lacks

// ---- the monitor: the picture or the message, and on top of it the panel

static char stats_lines[STATS_LINES][STATS_WIDTH + 1];

static struct rect panel(void)
{
    const char *all[STATS_LINES];
    for (int i = 0; i < STATS_LINES; i++) all[i] = stats_lines[i];
    return screen_panel(&screen, STATS_WIDTH, all, STATS_LINES);
}

static void show(int x, int y, int w, int h)                   // the panel is in px before anything is shown: no flicker
{
    if (stats) panel();
    screen_show(&screen, x, y, w, h);
}

// ---- called by libvncclient

static void library_says(const char *fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    vsnprintf(library, sizeof library, fmt, a);
    va_end(a);
    library[strcspn(library, "\r\n")] = 0;
    if (getenv("VNC_BOOT_DEBUG")) say("libvncclient: %s", library);
}

static void show_all(void)                                     // the first picture; or it, or the monitor, has a new size
{
    if (!screen.px) return;                                    // no monitor now; all of it is drawn when there is one again
    scale_init(&scale, vnc->width, vnc->height, screen.w, screen.h);
    left = (screen.w - scale.dw) / 2;
    top = (screen.h - scale.dh) / 2;
    memset(screen.px, 0, (size_t)screen.w * screen.h * sizeof *screen.px);
    scale_draw(&scale, picture, screen.px + (size_t)top * screen.w + left, screen.w, (struct rect){ 0, 0, vnc->width, vnc->height });
    show(0, 0, screen.w, screen.h);
}

static rfbBool new_size(rfbClient *c)
{
    if (c->width < 1 || c->height < 1) {
        library_says("its screen has no size (%dx%d)", c->width, c->height);
        return FALSE;
    }
    free(picture);
    picture = NULL;
    c->frameBuffer = NULL;
    malloc_trim(0);                                            // else malloc keeps some of it, and the next large screen is refused
    // 4 bytes for each pixel here, and up to 8 while libvncclient unpacks a screen that comes in one piece
    long total, available;
    memory(&total, &available);
    if ((long)c->width * c->height > available * 1024 / 12) {
        library_says("its screen of %dx%d is too large for the memory of this Pi", c->width, c->height);
        return FALSE;
    }
    picture = calloc((size_t)c->width * c->height, sizeof *picture);
    c->frameBuffer = (uint8_t *)picture;
    if (!picture) return FALSE;
    vnc = c;
    missing = (long)c->width * c->height;
    if (drawn) show_all();
    return TRUE;
}

static void new_pixels(rfbClient *c, int x, int y, int w, int h)
{
    (void)c;
    if (!drawn) {                                              // until the first picture is complete the message stays: no blinking
        missing -= (long)w * h;
        return;
    }
    if (!screen.px) return;
    struct rect r = scale_draw(&scale, picture, screen.px + (size_t)top * screen.w + left, screen.w, (struct rect){ x, y, w, h });
    show(left + r.x, top + r.y, r.w, r.h);
}

static void all_pixels(rfbClient *c)
{
    if (drawn || !screen.px || (missing > 0 && now() - since < 5)) return;
    drawn = true;
    *told = 0;
    show_all();
    say("PICTURE on the screen: %s, \"%s\", %dx%d shown as %dx%d", server, c->desktopName, c->width, c->height, scale.dw, scale.dh);
}

static char *password(rfbClient *c)
{
    (void)c;
    wants_password = true;
    return strdup(conf->password);
}

static rfbCredential *credential(rfbClient *c, int type)
{
    // Not without an account in vnc.txt, and not to a server that wants it unencrypted
    if (type != rfbCredentialTypeUser || !*conf->user || c->subAuthScheme == rfbVeNCryptPlain) return NULL;
    wants_password = true;
    rfbCredential *k = calloc(1, sizeof *k);
    k->userCredential.username = strdup(conf->user);
    k->userCredential.password = strdup(conf->password);
    return k;
}

// ---- connection

static void drop(const char *why)
{
    if (!vnc) return;
    say("connection to %s ended after %.0f s: %s", server, now() - since, why);
    snprintf(reason, sizeof reason, "%c%s", toupper(*why), why + 1);
    vnc->frameBuffer = NULL;
    rfbClientCleanup(vnc);
    vnc = NULL;
    drawn = false;
    since = now();
    retry = now() + 1;
}

static int dial(const char *host, int port)
{
    struct addrinfo hints = { .ai_socktype = SOCK_STREAM }, *all;
    char service[8];
    snprintf(service, sizeof service, "%d", port);
    int e = getaddrinfo(host, service, &hints, &all), fd = -1;
    if (e) {
        snprintf(reason, sizeof reason, "%s: %s", host, gai_strerror(e));
        return -1;
    }
    for (struct addrinfo *a = all; a && fd < 0; a = a->ai_next) {
        fd = socket(a->ai_family, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        if (fd < 0) continue;
        e = connect(fd, a->ai_addr, a->ai_addrlen) ? errno : 0;
        if (e == EINPROGRESS) {
            struct pollfd p = { .fd = fd, .events = POLLOUT };
            socklen_t size = sizeof e;
            if (poll(&p, 1, 3000) <= 0) e = ETIMEDOUT;
            else getsockopt(fd, SOL_SOCKET, SO_ERROR, &e, &size);
        }
        if (e) {
            snprintf(reason, sizeof reason, "%s", e == ECONNREFUSED ? "The computer is there, but no VNC server runs on it" :
                     e == ETIMEDOUT || e == EHOSTUNREACH ? "Nothing answers at this address" : strerror(e));
            close(fd);
            fd = -1;
        }
    }
    freeaddrinfo(all);
    if (fd < 0) return -1;
    // Wait inside read() for the rest of a large picture. libvncclient would count every pause between two pieces as a
    // tenth of a second, however short, and give up a 4K picture after one second. So: 10 waits of 1 second without any data.
    struct timeval wait = { .tv_sec = 1 };
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) & ~O_NONBLOCK);
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
    // A cable that is pulled somewhere on the way says nothing. These find out in about 11 seconds.
    int yes = 1, idle = 5, every = 2, times = 3;
    unsigned unanswered = 10000;
    setsockopt(fd, SOL_SOCKET, SO_KEEPALIVE, &yes, sizeof yes);
    setsockopt(fd, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof idle);
    setsockopt(fd, IPPROTO_TCP, TCP_KEEPINTVL, &every, sizeof every);
    setsockopt(fd, IPPROTO_TCP, TCP_KEEPCNT, &times, sizeof times);
    setsockopt(fd, IPPROTO_TCP, TCP_USER_TIMEOUT, &unanswered, sizeof unanswered);
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof yes);
    return fd;
}

static bool same_name(const char *a, const char *b)            // a Mac calls itself "Anna’s Mac"; people type "Anna's Mac"
{
    for (;; a++, b++) {
        bool curly_a = !strncmp(a, "\u2019", 3), curly_b = !strncmp(b, "\u2019", 3);
        if ((curly_a ? '\'' : tolower((unsigned char)*a)) != (curly_b ? '\'' : tolower((unsigned char)*b))) return false;
        if (!*a) return true;
        a += curly_a ? 2 : 0;
        b += curly_b ? 2 : 0;
    }
}

static bool choose(const struct net *n, char *host, size_t size, int *port)   // vnc.txt names a server, or says "find"
{
    if (strncasecmp(conf->server, "find", 4) || (conf->server[4] && conf->server[4] != ' ')) {
        snprintf(host, size, "%s", conf->server);
        *port = conf->port;
        snprintf(server, sizeof server, "%s:%d", host, *port);
        return true;
    }
    const char *name = conf->server + 4 + strspn(conf->server + 4, " ");
    struct found f[16];
    int count = find_servers(f, 16, n, 1200);
    for (int i = 0; i < count; i++) {
        if (*name && !same_name(name, f[i].name)) continue;
        snprintf(host, size, "%s", f[i].host);
        *port = f[i].port;
        snprintf(server, sizeof server, "%s (%s:%d)", f[i].name, host, *port);
        return true;
    }
    *server = 0;
    if (count) snprintf(reason, sizeof reason, "There is \"%s\", but not \"%s\"", f[0].name, name);
    else snprintf(reason, sizeof reason, "No VNC server has announced itself on this network yet. Not every one does that: then write its address into vnc.txt");
    return false;
}

// The library sends everything through this function, and finds ours first. We only change its list of encodings: it always asks for
// "ExtendedDesktopSize" (-308), but ignores a new size that QEMU and wayvnc announce in it, and then the connection breaks. They all
// know the plain "DesktopSize" (-223) too.
rfbBool WriteToRFBServer(rfbClient *c, const char *out, unsigned n)
{
    static rfbBool (*library_write)(rfbClient *, const char *, unsigned);
    if (!library_write) *(void **)&library_write = dlsym(RTLD_NEXT, "WriteToRFBServer");
    int32_t list[64];
    if (n >= 8 && n <= sizeof list && n % 4 == 0 && out[0] == rfbSetEncodings && n / 4 - 1 == (unsigned)((uint8_t)out[2] << 8 | (uint8_t)out[3])) {
        memcpy(list, out, n);
        for (unsigned i = 1; i < n / 4; i++)
            if (list[i] == (int32_t)htonl(-308)) list[i] = htonl(-223);
        out = (char *)list;
    }
    return library_write(c, out, n);
}

// The same for what comes in. libvncclient decodes whatever a server sends, asked for or not, and its decoder for TRLE (15) writes past
// its memory when the server wants that (0.9.15). We never ask for TRLE: whoever sends the head of such a piece gets no further.
rfbBool ReadFromRFBServer(rfbClient *c, char *out, unsigned n)
{
    static rfbBool (*library_read)(rfbClient *, char *, unsigned);
    if (!library_read) *(void **)&library_read = dlsym(RTLD_NEXT, "ReadFromRFBServer");
    if (!library_read(c, out, n)) return FALSE;
    if (n == sz_rfbFramebufferUpdateRectHeader && !memcmp(out + 8, "\0\0\0\x0f", 4)) {
        library_says("it sends a kind of picture that we did not ask for (TRLE)");
        return FALSE;
    }
    return TRUE;
}

static void connect_now(const struct net *n)
{
    char host[128], before[sizeof reason];
    int port;
    snprintf(before, sizeof before, "%s", reason);
    retry = now() + 2;
    wants_password = false;
    int fd = choose(n, host, sizeof host, &port) ? dial(host, port) : -1;
    if (fd >= 0) {
        rfbClient *c = rfbGetClient(8, 3, 4);
        static uint32_t with_user[] = { rfbARD, rfbVeNCrypt, rfbTLS, rfbVncAuth, rfbNoAuth, 0 };
        SetClientAuthSchemes(c, *conf->user ? with_user : with_user + 1, -1);   // a Mac offers its accounts first
        c->format.redShift = 16, c->format.greenShift = 8, c->format.blueShift = 0;
        c->serverHost = strdup(host);
        c->serverPort = port;
        c->sock = fd;
        c->listenSpecified = TRUE;                             // "the connection is there already"
        c->programName = "vnc-boot";
        c->canHandleNewFBSize = TRUE;
        c->readTimeout = 1;                                    // see dial(): 10 waits
        c->appData.shareDesktop = TRUE;
        c->appData.viewOnly = conf->view_only;
        c->appData.enableJPEG = FALSE;                         // on a cable there is room for the exact picture
        c->appData.compressLevel = 1;
        c->appData.useRemoteCursor = FALSE;                    // the server draws its own cursor into the picture
        c->MallocFrameBuffer = new_size;
        c->GotFrameBufferUpdate = new_pixels;
        c->FinishedFrameBufferUpdate = all_pixels;
        c->GetPassword = password;
        c->GetCredential = credential;
        *library = 0;
        if (rfbInitClient(c, NULL, NULL)) {                    // on failure it has freed c already
            vnc = c;
            heard = asked = since = now();
            *reason = 0;
            say("connected to %s, \"%s\"%s", server, c->desktopName, conf->view_only ? ", view only" : "");
            return;
        }
        vnc = NULL;
        if (wants_password) {
            snprintf(reason, sizeof reason, *conf->password ? "The server does not accept the password in vnc.txt"
                                                            : "The server wants a password; put it into vnc.txt");
            retry = now() + 30;                                // many servers lock out who tries too often
        } else if (!*conf->user && (strstr(library, ": 30") || strstr(library, ", 30"))) {     // the ways to log in that it offers
            snprintf(reason, sizeof reason, "It wants an account, as a Mac does: fill in user and password in vnc.txt");
        } else if (strstr(library, "too large")) {
            snprintf(reason, sizeof reason, "%c%s", toupper(*library), library + 1);
        } else {
            snprintf(reason, sizeof reason, "It does not speak VNC with us: %s", *library ? library : "it closed the connection");
        }
    }
    if (strcmp(before, reason)) say("no picture: %s%s%s", *server ? server : "", *server ? ": " : "", reason);
}

// ---- input goes to the server

static void send_key(void *ctx, uint32_t keysym, bool down)
{
    (void)ctx;
    if (vnc && drawn && !conf->view_only) SendKeyEvent(vnc, keysym, down);
}

static void send_pointer(void *ctx, int x, int y, int buttons)
{
    (void)ctx;
    if (!vnc || !drawn || conf->view_only || !scale.dw) return;
    x = (int)((long)(x - left) * vnc->width / scale.dw);
    y = (int)((long)(y - top) * vnc->height / scale.dh);
    x = x < 0 ? 0 : x >= vnc->width ? vnc->width - 1 : x;
    y = y < 0 ? 0 : y >= vnc->height ? vnc->height - 1 : y;
    SendPointerEvent(vnc, x, y, buttons);
}

static void turn_stats(void *ctx)
{
    (void)ctx;
    stats = !stats;
    if (stats) stats_read(stats_lines);
    if (vnc && drawn && screen.px) show_all();                 // the waiting screen is drawn every second anyway
}

// ---- the waiting screen

#define LINES 14
static char lines[LINES][80];
static int line_count;

static void line(const char *fmt, ...)                         // long ones go on in the next line
{
    char all[400], *s = all;
    va_list a;
    va_start(a, fmt);
    vsnprintf(all, sizeof all, fmt, a);
    va_end(a);
    int room = screen.w / 16 - 4;
    if (room > 76) room = 76;
    while (line_count < LINES) {
        int n = strlen(s);
        if (n > room)
            for (n = room; n > room / 2 && s[n] != ' ';) n--;
        snprintf(lines[line_count++], sizeof *lines, "%.*s", n, s);
        s += n + (s[n] == ' ');
        if (!*s) break;
    }
}

static void waiting(const struct net *n)
{
    char title[80];
    int seconds = (int)(now() - since);
    line_count = 0;
    if (*conf->error) {
        snprintf(title, sizeof title, "The settings file has a mistake");
        line("%s", conf->error);
        line(" ");
        line("Put the SD card into a computer, correct vnc.txt, and start again");
    } else if (*conf->wifi && !n->cable) {
        char why[100] = "";
        FILE *f = fopen(WIFI_STATE, "r");
        if (f) {
            if (fgets(why, sizeof why, f)) why[strcspn(why, "\n")] = 0;
            fclose(f);
        }
        snprintf(title, sizeof title, "No network yet");
        line("Wi-Fi \"%s\"", conf->wifi);
        line("%s", n->radio && *why ? why : seconds < 30 ? "Waiting for the Wi-Fi card of this Pi" : "This Pi has no Wi-Fi card that works");
        if (!*conf->wifi_password) line("wifi_password is empty: that is right only for a Wi-Fi without one");
        if (n->wired) {
            line(" ");
            line("A network cable works too");
        }
    } else if (!n->wired && !n->cable) {
        snprintf(title, sizeof title, "No network yet");
        line("This Pi has no Ethernet port that works, so it needs Wi-Fi");
        line(" ");
        line("Put the SD card into a computer, fill in wifi, wifi_password and wifi_country in vnc.txt, and start again");
    } else if (!n->cable) {
        snprintf(title, sizeof title, "No network cable");
        line("Plug a cable into the Ethernet port%s", n->radio ? ", or fill in wifi in vnc.txt" : "");
    } else if (!*n->address) {
        snprintf(title, sizeof title, "Waiting for a network address");
        line("The %s; the network has not given this Pi an address yet", n->wifi ? "Wi-Fi is connected" : "cable is in");
    } else if (!*server) {
        snprintf(title, sizeof title, "Looking for a screen to show");
        line("%s", *reason ? reason : "Asking the network for VNC servers");
    } else if (vnc) {
        snprintf(title, sizeof title, "Connected");
        line("%s", server);
        line("Its first picture is on the way");
    } else {
        snprintf(title, sizeof title, "Waiting for the remote screen");
        line("%s", server);
        line("%s", *reason ? reason : "Connecting");
    }
    char words[sizeof told];                                   // the log has them too, once
    int size = snprintf(words, sizeof words, "%s:", title);
    for (int i = 0; i < line_count && size < (int)sizeof words; i++) size += snprintf(words + size, sizeof words - size, " %s", lines[i]);
    if (strcmp(words, told)) say("on the screen: %s", strcpy(told, words));
    line(" ");
    line("This Pi: %s", *n->address ? n->address : "no address");
    line("Waiting for %d:%02d", seconds / 60, seconds % 60);
    const char *all[LINES];
    for (int i = 0; i < line_count; i++) all[i] = lines[i];
    screen_message(&screen, title, all, line_count);
    show(0, 0, screen.w, screen.h);
}

// ---- once a second

static void look_at_network(struct net *n)
{
    static struct net old = { .index = -1 };
    net_state(n);
    if (n->index != old.index || n->cable != old.cable || strcmp(n->address, old.address)) {
        if (!*n->card) say("network: no card");
        else say("network: %s, %s %s, address %s", n->card, n->wifi ? "Wi-Fi" : "cable", n->cable ? "in" : "out", *n->address ? n->address : "none");
    }
    old = *n;
}

static bool look_at_monitor(void)
{
    static bool told;
    if (screen.px && !screen_lost(&screen)) return true;
    if (screen.px) say("the monitor or its driver changed");
    screen_close(&screen);
    if (screen_open(&screen, conf->resolution)) {
        if (!told) say("no monitor yet");
        told = true;
        return false;
    }
    told = false;
    say("monitor: %s", screen.what);
    if (vnc && drawn) show_all();
    return true;
}

static void every_second(void)
{
    static int offline;
    struct net n;
    look_at_network(&n);
    bool monitor = look_at_monitor();
    if (monitor) input_scan(screen.w, screen.h);
    if (monitor && stats) {
        stats_read(stats_lines);
        if (vnc && drawn) {
            struct rect r = panel();
            screen_show(&screen, r.x, r.y, r.w, r.h);
        }
    }
    if (vnc) {
        offline = n.cable && *n.address && net_still_ours(vnc->sock) ? 0 : offline + 1;        // a picture that runs over one card goes on
        if (offline >= 3) drop(n.cable ? "this Pi lost its address" : *conf->wifi ? "the network is gone" : "the network cable is out");
        else if (now() - heard > 12) drop("the server stopped answering");
        else if (now() - heard > 4 && now() - asked > 4) {     // nothing moves on its screen, or it is gone: ask for one pixel
            asked = now();
            SendFramebufferUpdateRequest(vnc, 0, 0, 1, 1, FALSE);
        }
    }
    if (!monitor || (vnc && drawn)) return;
    waiting(&n);
    if (!vnc && !*conf->error && n.cable && *n.address && now() >= retry) {
        connect_now(&n);
        waiting(&n);
    }
}

int view(const struct config *c)
{
    conf = c;
    stats = c->stats;
    signal(SIGPIPE, SIG_IGN);
    gcry_check_version(NULL);                                  // libvncclient uses it for passwords, but does not start it
    gcry_control(GCRYCTL_INITIALIZATION_FINISHED, 0);
    rfbClientLog = rfbClientErr = library_says;
    if (*c->error) say("%s", c->error);
    if (ioctl(0, KDSETMODE, KD_GRAPHICS)) say("not on a text console (%s): it may write over the picture", strerror(errno));
    if (input_init(c->keyboard, (struct input_events){ .key = send_key, .pointer = send_pointer, .stats = turn_stats })) {
        static struct config changed;
        changed = *c;
        if (!*changed.error) snprintf(changed.error, sizeof changed.error, "vnc.txt: there is no keyboard \"%s\"", c->keyboard);
        conf = &changed;
        say("%s", changed.error);
        if (input_init("us", (struct input_events){ .key = send_key, .pointer = send_pointer, .stats = turn_stats })) return 1;
    }
    since = now();
    for (double due = 0;;) {
        if (now() >= due) {
            every_second();
            due = now() + 1;
        }
        struct pollfd p[33] = { { .fd = vnc ? vnc->sock : -1, .events = POLLIN } };
        int inputs = input_poll(p + 1, 32), ms = (int)((due - now()) * 1000) + 1;
        poll(p, inputs + 1, vnc && vnc->buffered ? 0 : ms > 0 ? ms : 0);
        input_read(p + 1, inputs);
        if (vnc && (p[0].revents || vnc->buffered)) {
            *library = 0;
            if (!HandleRFBServerMessage(vnc)) {
                drop(!*library || strstr(library, "closed") ? "the server closed the connection" : library);
                due = 0;
            }
            heard = now();                                     // a large picture may have taken a while
        }
    }
}
