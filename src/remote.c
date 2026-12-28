// The server that we show. A thread of its own finds it, logs in, and puts what comes into a picture in memory; and when that ends,
// whatever the reason, it begins again. It never gives up. A second one asks the network for servers when somebody wants to see a list.
// So the main loop (view.c) never waits for a server: the pointer moves, and the desktop says what goes on.
#include "vnc-boot.h"
#include <ctype.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <malloc.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <pthread.h>
#include <rfb/rfbclient.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

struct remote remote;
static const struct config *conf;

// Touched only in one's turn, like all of "remote"
static rfbClient *vnc;                                         // NULL: not logged in
static uint32_t *picture;                                      // the server's screen as it sent it
static int line = -1;                                          // our own hold on the socket: to hang up, whatever libvncclient is doing with it
static double dialled, asked;                                  // when the log-in began, 0: none goes on; our last question for a sign of life
static const char *stop;                                       // why the main loop has hung up

// These need no turn
static _Atomic double heard;                                   // the server's last sign of life
static atomic_ullong received;
static _Thread_local char library[200];                        // the last word of libvncclient
static bool wants_password, first;                             // only the thread of the connection knows them; first: see ReadFromRFBServer
static long missing;                                           // nor any other these: pixels that the picture lacks before it is complete ...
static double resized;                                         // ... since it got this size

// ---- turns

static pthread_mutex_t turn = PTHREAD_MUTEX_INITIALIZER, next = PTHREAD_MUTEX_INITIALIZER;

void my_turn(void)
{
    pthread_mutex_lock(&next);
    pthread_mutex_lock(&turn);
    pthread_mutex_unlock(&next);
}

void your_turn(void) { pthread_mutex_unlock(&turn); }

static void nap(int ms) { poll(NULL, 0, ms); }

// ---- called by libvncclient

static void library_says(const char *fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    vsnprintf(library, sizeof library, fmt, a);
    va_end(a);
    library[strcspn(library, "\r\n")] = 0;
    plain(library);
    if (strstr(library, "authentication succeeded")) wants_password = false;           // what goes wrong now has another reason
    if (getenv("VNC_BOOT_DEBUG")) say("libvncclient: %s", library);
}

static void forget_picture(void)
{
    remote.complete = false;
    remote.picture = NULL;
    free(picture);
    picture = NULL;
    malloc_trim(0);                                            // else malloc keeps some of it, and the next large screen is refused
}

static rfbBool new_size(rfbClient *c)
{
    if (c->width < 1 || c->height < 1) {
        library_says("its screen has no size (%dx%d)", c->width, c->height);
        return FALSE;
    }
    my_turn();
    forget_picture();
    // 4 bytes for each pixel here, and up to 8 while libvncclient unpacks a screen that comes in one piece
    long total, available;
    memory(&total, &available);
    const bool fits = (long)c->width * c->height <= available * 1024 / 12;
    if (fits) picture = calloc((size_t)c->width * c->height, sizeof *picture);
    else library_says("its screen of %dx%d is too large for the memory of this Pi", c->width, c->height);
    c->frameBuffer = (uint8_t *)picture;
    remote.picture = picture;
    remote.w = c->width;
    remote.h = c->height;
    missing = (long)c->width * c->height;
    resized = now();
    view_resized();
    your_turn();
    return picture != NULL;
}

static void new_pixels(rfbClient *c, int x, int y, int w, int h)
{
    (void)c;
    if (!remote.complete) {                                    // until all of it is there, nobody sees it: no blinking, no half pictures
        missing -= (long)w * h;
        return;
    }
    my_turn();
    view_pixels((struct rect){ x, y, w, h });
    your_turn();
}

static void all_pixels(rfbClient *c)
{
    (void)c;
    if (remote.complete || (missing > 0 && now() - resized <= 5)) return;
    my_turn();
    remote.complete = true;
    your_turn();
    view_news();
}

static char *password(rfbClient *c)
{
    (void)c;
    wants_password = true;
    return *conf->password ? strdup(conf->password) : NULL;    // the library would not free an empty one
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

// libvncclient sends everything through the next function, and finds ours first. We change its list of encodings: it always asks for
// "ExtendedDesktopSize" (-308), but ignores a new size that QEMU and wayvnc announce in it, and then the connection breaks. They all
// know the plain "DesktopSize" (-223) too. And two threads send: each message stays in one piece, and a server that no longer takes
// anything costs the main loop a second, once.
rfbBool WriteToRFBServer(rfbClient *c, const char *out, unsigned n)
{
    static rfbBool (*library_write)(rfbClient *, const char *, unsigned);
    static pthread_mutex_t one = PTHREAD_MUTEX_INITIALIZER;
    int32_t list[64];
    if (n >= 8 && n <= sizeof list && n % 4 == 0 && out[0] == rfbSetEncodings && n / 4 - 1 == (unsigned)((uint8_t)out[2] << 8 | (uint8_t)out[3])) {
        memcpy(list, out, n);
        for (unsigned i = 1; i < n / 4; i++)
            if (list[i] == (int32_t)htonl(-308)) list[i] = htonl(-223);
        out = (char *)list;
    }
    struct pollfd p = { .fd = c->sock, .events = POLLOUT };
    pthread_mutex_lock(&one);
    if (!library_write) *(void **)&library_write = dlsym(RTLD_NEXT, "WriteToRFBServer");
    const rfbBool sent = poll(&p, 1, 1000) > 0 && library_write(c, out, n);
    pthread_mutex_unlock(&one);
    return sent;
}

// The same for what comes in, in parts: each of them is a sign of life. libvncclient does whatever a server wants, asked for or not:
// - A server of the oldest kind (3.3) picks the way to log in alone. Those have two; libvncclient would go along with all that it knows.
// - Its decoder for TRLE (15) writes past its memory when the server wants that (0.9.15). We never ask for TRLE: whoever sends the head of
//   such a piece gets no further.
rfbBool ReadFromRFBServer(rfbClient *c, char *out, unsigned n)
{
    static rfbBool (*library_read)(rfbClient *, char *, unsigned);
    if (!library_read) *(void **)&library_read = dlsym(RTLD_NEXT, "ReadFromRFBServer");
    for (unsigned at = 0, part; at < n; at += part) {
        part = n - at < 65536 ? n - at : 65536;
        if (!library_read(c, out + at, part)) return FALSE;
        heard = now();
        received += part;
    }
    if (n == 4 && first && (c->major != 3 || c->minor < 7)) {
        first = false;
        if (memcmp(out, "\0\0\0", 3) || (uint8_t)out[3] > rfbVncAuth) {
            library_says("it wants a way to log in that nobody has asked for");
            return FALSE;
        }
    }
    // The library reads such a head into a place of its own, but colours, which may look the same, into *c
    if (n == sz_rfbFramebufferUpdateRectHeader && (uintptr_t)out - (uintptr_t)c >= sizeof *c && !memcmp(out + 8, "\0\0\0\x0f", 4)) {
        library_says("it sends a kind of picture that we did not ask for (TRLE)");
        return FALSE;
    }
    return TRUE;
}

// And for the keys of a Mac's way to log in: they are made of a large number from the server. libgcrypt ends the whole program when that is 0
// or has less than 8 bytes, and with 65535 it would take hours. A Mac sends 128.
int dh_generate_keypair(uint8_t *ours, uint8_t *open, const uint8_t *gen, size_t gen_size, const uint8_t *prime, size_t size)
{
    static int (*library_keys)(uint8_t *, uint8_t *, const uint8_t *, size_t, const uint8_t *, size_t);
    if (!library_keys) *(void **)&library_keys = dlsym(RTLD_NEXT, "dh_generate_keypair");
    bool some = false;
    for (size_t i = 0; i < size; i++) some |= prime[i];
    return some && size >= 8 && size <= 1024 && library_keys && library_keys(ours, open, gen, gen_size, prime, size);
}

// ---- which server

bool searches(const struct config *c) { return !strncasecmp(c->server, "find", 4) && (!c->server[4] || c->server[4] == ' '); }

bool same_server(const struct found *a, const struct found *b) { return a->port == b->port && !strcmp(a->host, b->host); }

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

static void name_server(const struct found *f)
{
    if (same_server(f, &remote.home)) snprintf(remote.server, sizeof remote.server, "%s:%d", conf->server, conf->port);
    else snprintf(remote.server, sizeof remote.server, "%s (%s:%d)", f->name, f->host, f->port);
}

static int servers(struct found *list)                         // asks the network; at most SERVERS
{
    static pthread_mutex_t one = PTHREAD_MUTEX_INITIALIZER;    // find.c does one at a time
    my_turn();
    const struct net n = remote.net;
    your_turn();
    pthread_mutex_lock(&one);
    const int count = find_servers(list, SERVERS, &n, 1200);
    pthread_mutex_unlock(&one);
    my_turn();
    memcpy(remote.seen, list, count * sizeof *list);
    remote.seen_count = count;
    if (count) remote.nobody = false;
    your_turn();
    view_news();
    return count;
}

// Whom to call: vnc.txt names a server, or says "find" or "find NAME"; or somebody has clicked on one.
struct call { char host[128]; int port; bool home; };          // home: the one that vnc.txt names

static bool choose(struct call *to, char *why, size_t room)    // false: there is none, and why
{
    my_turn();
    const struct found last = remote.last;
    const bool home = !searches(conf) && !remote.pick.port, known = home || remote.pick.port;
    *to = (struct call){ .port = home ? conf->port : remote.pick.port, .home = home };
    remote.chosen = home ? remote.home : remote.pick;          // a click counts from now on, also one on the server that we had
    if (known) {                                               // it means that address: anybody can announce the same name, and would get the password
        snprintf(to->host, sizeof to->host, "%s", home ? conf->server : remote.pick.host);
        name_server(&remote.chosen);
    }
    your_turn();
    if (known) return true;
    const char *name = conf->server + 4 + strspn(conf->server + 4, " ");
    struct found f[SERVERS + 1];
    int count = servers(f), at = -1;
    for (int i = 0; i < count && at < 0; i++)
        if (!*name || same_name(name, f[i].name)) at = i;
    if (at < 0 && last.port && (!*name || same_name(name, last.name))) f[at = count] = last;   // it does not announce itself now? Where it was
    my_turn();
    const bool found = at >= 0 && !remote.another;             // somebody may have clicked meanwhile
    if (found) {
        snprintf(to->host, sizeof to->host, "%s", f[at].host);
        to->port = f[at].port;
        remote.chosen = f[at];
        if (!*remote.server) *remote.reason = 0;               // that was: there is none
        name_server(&f[at]);
    } else if (!remote.another) {
        *remote.server = 0;
        if (count) snprintf(why, room, "There is \"%s\", but not \"%s\"", f[0].name, name);
        else snprintf(why, room, "No VNC server has announced itself on this network yet. Not every one does that: then write its address into vnc.txt");
    }
    your_turn();
    return found;
}

static bool hold(int fd)                                       // from now on the main loop can hang up. false: it wanted that already
{
    my_turn();
    if (line >= 0) close(line);
    line = stop || fd < 0 ? -1 : fcntl(fd, F_DUPFD_CLOEXEC, 0);
    your_turn();
    return line >= 0;
}

static void hang_up(const char *why)                           // in the main loop's turn
{
    if (!stop) stop = why;
    if (line >= 0) shutdown(line, SHUT_RDWR);                  // whoever waits for this socket wakes up at once
}

static int dial(const struct call *to, char *why, size_t room)
{
    struct addrinfo hints = { .ai_socktype = SOCK_STREAM }, *all;
    char service[8];
    snprintf(service, sizeof service, "%d", to->port);
    int e = getaddrinfo(to->host, service, &hints, &all), fd = -1;
    if (e) {
        snprintf(why, room, "%s: %s", to->host, gai_strerror(e));
        return -1;
    }
    if (to->home) {                                            // now the desktop can list it with its address
        struct found f = { .port = to->port };
        snprintf(f.name, sizeof f.name, "%s", conf->server);
        const bool known = !getnameinfo(all->ai_addr, all->ai_addrlen, f.host, sizeof f.host, NULL, 0, NI_NUMERICHOST);
        my_turn();
        if (known) remote.home = f;
        if (known && !remote.another) remote.chosen = f;
        your_turn();
    }
    for (struct addrinfo *a = all; a && fd < 0; a = a->ai_next) {
        fd = socket(a->ai_family, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        if (fd < 0) continue;
        e = !hold(fd) ? ECANCELED : connect(fd, a->ai_addr, a->ai_addrlen) ? errno : 0;
        if (e == EINPROGRESS) {
            struct pollfd p = { .fd = fd, .events = POLLOUT };
            socklen_t size = sizeof e;
            if (poll(&p, 1, 3000) <= 0) e = ETIMEDOUT;
            else getsockopt(fd, SOL_SOCKET, SO_ERROR, &e, &size);
        }
        if (e) {
            snprintf(why, room, "%s", e == ECONNREFUSED ? "The computer is there, but no VNC server runs on it" :
                     e == ETIMEDOUT || e == EHOSTUNREACH ? "Nothing answers at this address" : strerror(e));
            close(fd);
            fd = -1;
        }
    }
    freeaddrinfo(all);
    if (fd < 0) return -1;
    // Wait inside read() for the rest of an answer. libvncclient would count every pause between two pieces as a tenth of a second,
    // however short, and give up after one second. So, as long as it logs in: 10 waits of 1 second without any data.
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

// ---- one connection, from the log-in to the end

static rfbClient *log_in(int fd, const struct call *to, char *why, size_t room, int *pause)
{
    static uint32_t with_user[] = { rfbARD, rfbVeNCrypt, rfbTLS, rfbVncAuth, rfbNoAuth, 0 };
    rfbClient *c = rfbGetClient(8, 3, 4);
    SetClientAuthSchemes(c, *conf->user ? with_user : with_user + 1, -1);              // a Mac offers its accounts first
    c->format.redShift = 16, c->format.greenShift = 8, c->format.blueShift = 0;
    free(c->serverHost);
    c->serverHost = strdup(to->host);
    c->serverPort = to->port;
    c->sock = fd;
    c->listenSpecified = TRUE;                                 // "the connection is there already"
    c->programName = "vnc-boot";
    c->canHandleNewFBSize = TRUE;
    c->readTimeout = 1;                                        // see dial(): 10 waits
    c->appData.shareDesktop = TRUE;
    c->appData.viewOnly = conf->view_only;
    c->appData.enableJPEG = FALSE;                             // on a cable there is room for the exact picture
    c->appData.compressLevel = 1;
    c->appData.useRemoteCursor = FALSE;                        // the server draws its own cursor into the picture
    c->MallocFrameBuffer = new_size;
    c->GotFrameBufferUpdate = new_pixels;
    c->FinishedFrameBufferUpdate = all_pixels;
    c->GetPassword = password;
    c->GetCredential = credential;
    *library = 0;
    wants_password = false;
    first = true;
    my_turn();
    dialled = now();
    your_turn();
    const bool in = rfbInitClient(c, NULL, NULL);              // on failure it has freed c already
    my_turn();
    dialled = 0;
    const char *stopped = stop;
    your_turn();
    if (in) return c;
    const bool silent = stopped || strstr(library, "timed out");
    if (strstr(library, "too large")) {
        snprintf(why, room, "%c%s", toupper(*library), library + 1);
    } else if (wants_password && silent) {
        snprintf(why, room, "The server got the password, but gives no answer");
    } else if (wants_password) {
        snprintf(why, room, *conf->password ? "The server does not accept the password in vnc.txt" : "The server wants a password; put it into vnc.txt");
        *pause = 30;                                           // many servers lock out who tries too often
    } else if (!*conf->user && (strstr(library, ": 30") || strstr(library, ", 30"))) {         // the ways to log in that it offers
        snprintf(why, room, "It wants an account, as a Mac does: fill in user and password in vnc.txt");
    } else {
        snprintf(why, room, "It does not speak VNC with us: %s", stopped ? stopped : *library ? library : "it closed the connection");
    }
    return NULL;
}

static void stay_connected(rfbClient *c)                       // until it is over
{
    char name[sizeof remote.server];                           // when another one is chosen, that one is in remote.server
    // While libvncclient waits for an encrypted answer, it keeps a lock that every key needs, too. Now it never waits there: a read says at
    // once that there is nothing yet, and then it waits without the lock. How long is up to remote_watch().
    fcntl(c->sock, F_SETFL, fcntl(c->sock, F_GETFL) | O_NONBLOCK);
    c->readTimeout = 0;
    my_turn();
    vnc = c;
    snprintf(name, sizeof name, "%s", remote.server);
    snprintf(remote.name, sizeof remote.name, "%s", c->desktopName ? c->desktopName : "");
    plain(remote.name);
    remote.ready = true;
    remote.last = remote.chosen;
    remote.since = heard = asked = now();
    *remote.reason = 0;
    say("connected to %s, \"%s\"%s", name, remote.name, conf->view_only ? ", view only" : "");
    your_turn();
    view_news();
    do *library = 0; while (HandleRFBServerMessage(c));
    my_turn();
    const char *why = stop ? stop : !*library || strstr(library, "closed") ? "the server closed the connection" :
                      !strncmp(library, "read (", 6) ? "the connection broke" : library;               // the number behind it is of no use to anybody
    say("connection to %s ended after %.0f s: %s", name, now() - remote.since, why);
    if (!remote.another) snprintf(remote.reason, sizeof remote.reason, "%c%s", toupper(*why), why + 1);
    vnc = NULL;
    remote.ready = false;
    remote.since = now();
    remote.retry = now() + 1;
    forget_picture();
    your_turn();
    view_news();
    c->frameBuffer = NULL;
    rfbClientCleanup(c);
}

static void attempt(void)
{
    struct call to;
    char why[sizeof remote.reason] = "";
    int pause = 2;
    my_turn();
    remote.another = false;
    remote.retry = now() + pause;
    stop = NULL;
    your_turn();
    const int fd = choose(&to, why, sizeof why) ? dial(&to, why, sizeof why) : -1;
    rfbClient *c = fd < 0 ? NULL : log_in(fd, &to, why, sizeof why, &pause);
    if (c) stay_connected(c);
    hold(-1);
    my_turn();
    if (!c && !remote.another) {
        if (strcmp(remote.reason, why)) say("no picture: %s%s%s", remote.server, *remote.server ? ": " : "", why);
        snprintf(remote.reason, sizeof remote.reason, "%s", why);
        remote.retry = now() + pause;
        remote.failed = true;
    }
    if (remote.another) {                                      // somebody has clicked meanwhile: on to that one
        name_server(remote.pick.port ? &remote.pick : &remote.home);
        *remote.reason = 0;
        remote.retry = 0;
    }
    your_turn();
    view_news();
}

static void *connection(void *nothing)
{
    for (;; nap(20)) {
        my_turn();
        const bool go = remote.go && now() >= remote.retry;
        your_turn();
        if (go) attempt();
    }
    return nothing;
}

static void *look(void *nothing)                               // the connection may be busy with its server
{
    for (;; nap(50)) {
        my_turn();
        const bool wanted = remote.look, network = remote.net.cable && *remote.net.address;
        your_turn();
        if (!wanted) continue;
        struct found list[SERVERS];
        const bool nobody = network && !servers(list);
        my_turn();
        if (network) remote.nobody = nobody;
        remote.look = false;
        your_turn();
        view_news();
    }
    return nothing;
}

// ---- for the main loop, in its turn

void remote_start(const struct config *c)
{
    static pthread_t threads[2];
    conf = c;
    rfbClientLog = rfbClientErr = library_says;
    remote.since = now();
    if (pthread_create(&threads[0], NULL, connection, NULL) || pthread_create(&threads[1], NULL, look, NULL)) {
        say("cannot start a thread: %s", strerror(errno));
        exit(1);                                               // systemd starts it again
    }
}

void remote_go_to(const struct found *f)
{
    const bool this_one = same_server(f, &remote.chosen) && !remote.another;           // it is connected, or on its way, or it was the last one
    remote.retry = 0;
    remote.failed = false;                                     // that was the attempt before this wish
    if (same_server(f, &remote.home)) remote.pick.port = 0;
    else remote.last = remote.pick = *f;                       // and if it is gone, no other one takes its place
    if (this_one) return;
    remote.another = true;
    *remote.reason = 0;
    name_server(f);
    hang_up("another server was chosen");
}

void remote_watch(void)                                        // once a second, but less often where the desktop takes long to draw
{
    static int offline, unanswered;
    const struct net *n = &remote.net;
    if (dialled && now() - dialled > 20) hang_up("it takes too long to log in");
    // A picture that runs over one card goes on when the other one has an address, too
    offline = !vnc || (n->cable && *n->address && net_still_ours(line)) ? 0 : offline + 1;
    if (!vnc) return;
    const double silence = now() - heard;
    if (heard >= asked) unanswered = 0;
    if (offline >= 3) hang_up(n->cable ? "this Pi lost its address" : *conf->wifi ? "the network is gone" : "the network cable is out");
    else if (silence > 12 && unanswered > 1) hang_up("the server stopped answering");
    else if (silence > 4 && now() - asked > 4) {               // nothing moves on its screen, or it is gone: ask for one pixel
        asked = now();
        unanswered++;
        if (!SendFramebufferUpdateRequest(vnc, 0, 0, 1, 1, FALSE)) hang_up("the server takes nothing any more");
    }
}

unsigned long long remote_received(void) { return received; }

void remote_key(uint32_t keysym, bool down)
{
    if (vnc && !stop && !SendKeyEvent(vnc, keysym, down)) hang_up("the server takes nothing any more");
}

void remote_pointer(int x, int y, int buttons)
{
    x = x < 0 ? 0 : x >= remote.w ? remote.w - 1 : x;
    y = y < 0 ? 0 : y >= remote.h ? remote.h - 1 : y;
    if (vnc && !stop && !SendPointerEvent(vnc, x, y, buttons)) hang_up("the server takes nothing any more");
}
