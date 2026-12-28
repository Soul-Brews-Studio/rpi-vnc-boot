// The main loop: it has the monitor, the keyboard and the mouse. The monitor shows the desktop of Cat Lab OS or the remote screen. The
// connection does not depend on that (remote.c): while the desktop is there, the remote picture is kept up to date in memory, so that it
// is there at once. Once a second it looks at the monitor, the input devices, the network and the server.
#include "vnc-boot.h"
#include <errno.h>
#include <gcrypt.h>
#include <linux/kd.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/eventfd.h>
#include <sys/ioctl.h>
#include <unistd.h>

static const struct config *conf;
static struct screen screen = { .fd = -1 };
static struct canvas monitor;                                  // the same pixels, for the desktop. No pixels: there is no monitor now
static struct scale scale;
static int left, top;                                          // of the remote picture on the monitor
static bool drawn;                                             // the monitor shows the remote screen, and not the desktop
static bool resized;                                           // ... which has another size now: until all of it is there, the old picture stays
static bool stats;                                             // the panel is on
static struct load load;
static unsigned rate;                                          // KB/s from the server
static enum { STAY, COMES, ASKED } wish;                       // the remote screen: not now; as soon as it is ready; and somebody waits for it
static bool picked;                                            // somebody has clicked on a server
static int muted;                                              // buttons that were down when the monitor changed: they count for neither side
static double quiet;                                           // the same for what goes down until then: it was meant for what was there before
static struct { int x, y, buttons; } told_server;              // of the mouse, the last time

static struct desk desk;
static struct shell shell;
static struct found listed[SERVERS + 1];                       // the servers on the desktop, as somebody sees them who clicks
static struct canvas still, behind;                            // the desktop without what moves; and only what is behind the first window
static bool there;                                             // the desktop is on the monitor, and somebody can click on it
static bool starting, begun;                                   // the first seconds: the cat, and not yet the desktop; and it is on the monitor
static bool news = true;                                       // the desktop should say something new
static double began;                                           // this program
static bool set_up;                                            // there was no mistake in vnc.txt, so the network is as it says. The keyboard is tried later
static char told[600];                                         // what the desktop said last
static int bell = -1;                                          // the other threads ring it: see view_news

void view_news(void) { eventfd_write(bell, 1); }

// ---- the remote screen, and on top of it the panel

static struct rect panel(void)                                 // it is made of glass: first what is behind it
{
    const struct rect r = desk_panel_place(&monitor);
    for (int y = r.y; y < r.y + r.h; y++) memset(screen.px + (size_t)y * screen.w + r.x, 0, r.w * sizeof *screen.px);
    const int x = (long)(r.x - left) * remote.w / scale.dw - 1, right = (long)(r.x + r.w - left) * remote.w / scale.dw + 2;
    const int y = (long)(r.y - top) * remote.h / scale.dh - 1, end = (long)(r.y + r.h - top) * remote.h / scale.dh + 2;
    scale_draw(&scale, remote.picture, screen.px + (size_t)top * screen.w + left, screen.w, (struct rect){ x, y, right - x, end - y });
    desk_panel(&monitor, &load);
    return r;
}

static void show(struct rect r)                                // the panel is in it before anybody sees it: no blinking
{
    const struct rect p = desk_panel_place(&monitor);
    if (stats && r.x < p.x + p.w && p.x < r.x + r.w && r.y < p.y + p.h && p.y < r.y + r.h) panel();
    screen_show(&screen, r.x, r.y, r.w, r.h);
}

static void show_all(void)
{
    memset(screen.px, 0, (size_t)screen.w * screen.h * sizeof *screen.px);
    scale_draw(&scale, remote.picture, screen.px + (size_t)top * screen.w + left, screen.w, (struct rect){ 0, 0, remote.w, remote.h });
    show((struct rect){ 0, 0, screen.w, screen.h });
}

static bool shows_all(void) { return drawn && !resized && remote.complete && screen.px; }

static void fit(void)                                          // the remote screen into this monitor
{
    if (!remote.picture || !screen.px) return;
    scale_init(&scale, remote.w, remote.h, screen.w, screen.h);
    left = (screen.w - scale.dw) / 2;
    top = (screen.h - scale.dh) / 2;
}

void view_resized(void)
{
    resized = true;
    fit();
}

void view_pixels(struct rect r)
{
    if (!shows_all()) return;
    r = scale_draw(&scale, remote.picture, screen.px + (size_t)top * screen.w + left, screen.w, r);
    show((struct rect){ left + r.x, top + r.y, r.w, r.h });
}

// ---- the desktop

static bool connected(void) { return remote.ready && !remote.another; }        // to the one that we want: the last one may need a moment to end

static const struct canvas *wall(int step, bool trouble)       // a picture for what goes on
{
    extern const uint8_t art_cable[], art_look[], art_connect[], art_alone[], art_end[];
    static const struct { const uint8_t *at, *end; } art[] = { { art_cable, art_look }, { art_look, art_connect }, { art_connect, art_alone },
                                                               { art_alone, art_end } };
    static struct canvas ready;                                // only one of them is in memory: a Pi with 512 MB has better use for it
    static int which = -1;
    const int i = desk.wireless ? 3 : step >= 3 ? 2 : step == 0 && trouble ? 0 : 1;    // the others show a network port, or a cable
    if (which != i || ready.w != screen.w || ready.h != screen.h) {
        if (ready.w != screen.w || ready.h != screen.h) {
            free(ready.px);
            ready = (struct canvas){ malloc((size_t)screen.w * screen.h * sizeof *ready.px), screen.w, screen.h };
        }
        if (ready.px && !paint_picture(&ready, art[i].at, art[i].end - art[i].at)) free(ready.px), ready.px = NULL;
        which = i;
        shell.all = true;
    }
    return ready.px ? &ready : NULL;
}

static void show_parts(const struct rect r[DESK_MOVES])
{
    for (int i = 0; i < DESK_MOVES; i++) if (r[i].w) screen_show(&screen, r[i].x, r[i].y, r[i].w, r[i].h);
}

static unsigned clock_ms(void) { return (unsigned long long)(now() * 1000); }

static void move(void)                                         // several times a second while something goes on, and for each move of the mouse
{
    struct rect r[DESK_MOVES] = { { 0, 0, screen.w, screen.h } };
    if (starting) {
        desk_start(&monitor, (now() - began) * 1000, !begun);
        begun = true;                                          // from now on only the bar grows
    } else {
        desk_move(&monitor, &still, &desk, &shell, clock_ms(), r);
    }
    show_parts(r);
}

static void paint(void)                                        // all of the desktop
{
    struct rect r[DESK_MOVES];
    if (still.px && behind.px) {
        desk_draw(&still, &behind, &desk, &shell);
        memcpy(screen.px, still.px, (size_t)screen.w * screen.h * sizeof *still.px);
        desk_move(&monitor, &still, &desk, &shell, clock_ms(), r);
    } else {                                                   // no memory: then nothing moves, and nobody can click
        shell.all = true;
        desk_draw(&monitor, &monitor, &desk, &shell);
    }
    screen_show(&screen, 0, 0, screen.w, screen.h);
}

static void list_servers(void)
{
    desk.servers = listed;
    desk.current = -1;
    desk.count = remote.seen_count;
    memcpy(listed, remote.seen, remote.seen_count * sizeof *listed);
    bool known = !remote.home.port;                            // the one in vnc.txt, too: so that somebody can come back to it
    for (int i = 0; i < remote.seen_count; i++) known |= same_server(&listed[i], &remote.home);
    if (!known) listed[desk.count++] = remote.home;
    for (int i = 0; connected() && i < desk.count; i++) if (same_server(&listed[i], &remote.chosen)) desk.current = i;
}

static const char *wifi_state(const struct net *n)             // why this Pi is not in the Wi-Fi network
{
    static char why[100];
    *why = 0;
    FILE *f = fopen(WIFI_STATE, "r");
    if (f) {
        if (fgets(why, sizeof why, f)) why[strcspn(why, "\n")] = 0;
        fclose(f);
    }
    return n->radio && *why ? why : now() - began < 30 ? "Waiting for the Wi-Fi card of this Pi" : "This Pi has no Wi-Fi card that works";
}

static void line(const char *fmt, ...)
{
    static char lines[WAITING_LINES][240];
    va_list a;
    if (desk.words.count == WAITING_LINES) return;
    va_start(a, fmt);
    vsnprintf(lines[desk.words.count], sizeof *lines, fmt, a);
    va_end(a);
    desk.words.lines[desk.words.count] = lines[desk.words.count];
    desk.words.count++;
}

static void words(const struct net *n)                         // what this Pi is waiting for, and what somebody can do about it
{
    const char *const port = n->radio ? "Plug a cable into the Ethernet port, or fill in wifi in vnc.txt" : "Plug a cable into the Ethernet port";
    const char *title, *why = *conf->wifi && !n->cable && set_up ? wifi_state(n) : "";
    const bool no_card = !strncmp(why, "This Pi has no", 14);
    const bool wrong = no_card || !strncmp(why, "The password", 12) || !strncmp(why, "It refuses", 10);
    desk.words = (struct waiting){ .step = !n->cable ? 0 : !*n->address ? 1 : !connected() ? 2 : !remote.complete ? 3 : 4 };
    if (*conf->error) {
        title = "The settings file has a mistake";
        desk.words.trouble = STUCK;
        line("%s", conf->error);
        line(" ");
        line("Put the SD card into a computer, correct vnc.txt, and start again");
    } else if (*conf->wifi && !n->cable) {
        title = "No network yet";
        desk.words.trouble = wrong ? STUCK : now() - remote.since > 20 ? AGAIN : NO_TROUBLE;
        line("Wi-Fi \"%s\"", conf->wifi);
        line("%s", why);
        if (!*conf->wifi_password) line("wifi_password is empty: that is right only for a Wi-Fi without one");
        if (n->wired) line("A network cable works too");
    } else if (!n->wired && !n->cable) {
        title = "No network yet";
        desk.words.trouble = STUCK;
        line("This Pi has no Ethernet port that works, so it needs Wi-Fi");
        line(" ");
        line("Put the SD card into a computer, fill in wifi, wifi_password and wifi_country in vnc.txt, and start again");
    } else if (n->off) {
        title = "Waiting for the network";
        line("The Ethernet port is not switched on yet");
    } else if (!n->cable) {
        title = "No network cable";
        desk.words.trouble = STUCK;
        line("%s", port);
    } else if (!*n->address) {
        title = "Waiting for a network address";
        line("The %s; the network has not given this Pi an address yet", n->wifi ? "Wi-Fi is connected" : "cable is in");
    } else if (connected()) {
        title = "Connected";
        line("%s", remote.server);
        line(remote.complete ? "Its picture is ready" : "Its first picture is on the way");
    } else {
        title = *remote.server ? "Waiting for the remote screen" : "Looking for a screen to show";
        desk.words.trouble = *remote.reason ? AGAIN : NO_TROUBLE;
        if (*remote.server) line("%s", remote.server);
        line("%s", *remote.reason ? remote.reason : *remote.server ? "Connecting" : "Asking the network for VNC servers");
    }
    desk.words.title = title;

    // The same for the window of the network alone: short, because it has its place beside the dock
    desk.online = n->cable;
    desk.wireless = n->cable ? n->wifi : *conf->wifi || !n->wired;
    desk.network[1] = desk.network[2] = "";
    if (!desk.wireless) {
        desk.network[0] = n->cable ? "The cable is in" : n->off ? "The port is not switched on yet" : "No network cable";
        desk.network[1] = n->cable ? "The Ethernet port works" : n->off ? "" : port;
    } else if (!set_up) {
        desk.network[0] = "The Wi-Fi is off";
        desk.network[1] = "Something is wrong with vnc.txt. The window \"Remote screen\" says what";
    } else if (!*conf->wifi) {
        desk.network[0] = "The Wi-Fi is not set up yet";
        desk.network[1] = "Fill in wifi, wifi_password and wifi_country in vnc.txt on the SD card";
    } else {
        desk.network[0] = n->cable ? "In the Wi-Fi network" : "Not in the Wi-Fi network";
        desk.network[1] = conf->wifi;
        desk.network[2] = n->cable ? "" : no_card ? why : wrong ? "The usual reason is a wrong password in vnc.txt" : "Is it switched on, and near enough?";
    }
}

static struct canvas empty(void)
{
    const struct canvas c = { malloc((size_t)screen.w * screen.h * sizeof *c.px), screen.w, screen.h };
    return c;
}

static void waiting(void)                                      // the desktop with all that is new
{
    static struct net n;
    static char name[sizeof remote.name];
    static double on;                                          // since when the network port is switched on
    n = remote.net;
    // A network card needs some seconds to say that there is a cable, or a Wi-Fi. Until then nothing is wrong, and the cat is there
    if (n.off) on = now();
    const bool early = now() - began < 5 || (n.wired && !n.cable && !*conf->wifi && now() - on < 5 && now() - began < 20);
    starting = starting && early && !*n.address && !*conf->error;
    news = false;
    if (starting) return move();
    words(&n);
    if (!still.px) still = empty();
    if (!behind.px) behind = empty();
    desk.wall = wall(desk.words.step, desk.words.trouble == STUCK);
    desk.address = n.address;
    desk.seconds = now() - remote.since;
    desk.fixed = set_up && strcasecmp(conf->address, "dhcp") && n.wifi == !!*conf->wifi;             // see setup.c: it is for one card
    desk.received = remote_received();
    desk.rate = rate;
    desk.looking = remote.look;
    desk.nobody = remote.nobody;
    desk.connected = connected();
    desk.ready = connected() && remote.complete;
    desk.view_only = conf->view_only;
    desk.mistake = *conf->error;
    snprintf(name, sizeof name, "%s", connected() ? remote.name : "");
    desk.name = name;
    desk.w = remote.w;
    desk.h = remote.h;
    desk.load = stats ? &load : NULL;
    list_servers();
    shell_news(&shell);
    int x, y, buttons;
    shell.pointer = input_pointer(&x, &y, &buttons);
    shell_pointer(&shell, &desk, x, y, there ? shell.buttons : 0);                     // something else may be under it now
    paint();
    there = still.px && behind.px;
    char said[sizeof told];                                    // the log has the words, too: once, and when they are really there
    int size = snprintf(said, sizeof said, "%s:", desk.words.title);
    for (int i = 0; i < desk.words.count && size < (int)sizeof said; i++)
        if (strcmp(desk.words.lines[i], " ")) size += snprintf(said + size, sizeof said - size, " %s", desk.words.lines[i]);
    if (strcmp(said, told)) say("on the screen: %s", strcpy(told, said));
}

// ---- from one to the other

static bool controls(void) { return drawn && remote.ready && !conf->view_only; }

static void tell_server(int x, int y, int buttons)
{
    if (!scale.dw) return;
    told_server.x = (long)(x - left) * remote.w / scale.dw;
    told_server.y = (long)(y - top) * remote.h / scale.dh;
    told_server.buttons = buttons;
    remote_pointer(told_server.x, told_server.y, buttons);
}

static void let_go(void)                                       // before the monitor shows something else: nothing stays pressed on the one side,
{                                                              // and what is still down does nothing on the other
    int x, y;
    input_let_go();
    if (controls() && told_server.buttons) remote_pointer(told_server.x, told_server.y, 0);
    told_server.buttons = 0;
    input_pointer(&x, &y, &muted);
}

static void show_remote(void)
{
    if (!drawn) let_go(), quiet = now() + 0.5;                 // a second click on "Show it" is not for the other computer
    const bool by_hand = !drawn && wish == ASKED;
    drawn = true;
    there = starting = picked = resized = false;
    wish = COMES;                                              // when this connection ends, the next one shows its picture, too
    *told = 0;
    show_all();
    say("PICTURE on the screen: %s, \"%s\", %dx%d shown as %dx%d", remote.server, remote.name, remote.w, remote.h, scale.dw, scale.dh);
    int x, y, buttons;
    if (input_pointer(&x, &y, &buttons) && by_hand && controls()) tell_server(x, y, 0);          // its pointer comes to the hand
}

static bool shows_itself(void)
{
    int x, y, buttons;
    input_pointer(&x, &y, &buttons);
    return wish != STAY && !buttons;                           // never while somebody drags a window
}

static void look_at_remote(void)                               // it may have changed while the others had their turn
{
    if (drawn && !remote.ready) {                              // the desktop says why
        let_go();
        quiet = now() + 1;                                     // who works there needs a moment to see it
        drawn = false;
        news = true;
    }
    if (remote.failed) {
        if (wish == ASKED) wish = picked ? STAY : COMES;       // who chose a server reads why, and may go on with something else
        picked = remote.failed = false;
        news = true;
    }
    if (!screen.px || !connected() || !remote.complete) return;
    static double ready;                                       // for which connection the log has the next words already
    if (drawn ? resized : shows_itself()) show_remote();
    else if (!drawn && ready != remote.since) say("the picture of %s is ready, \"%s\", %dx%d", remote.server, remote.name, remote.w, remote.h);
    ready = remote.since;
}

// ---- keyboard and mouse

static void measure(void)
{
    stats_read(&load);
    load.rate = rate;
}

static void turn_stats(void *ctx)
{
    (void)ctx;
    stats = !stats;
    if (stats) measure();
    if (shows_all()) show_all();
    news = true;
}

static void answer(enum ask what)                              // what a hand on the desktop has asked for
{
    if (shell.used && wish == COMES) wish = STAY;              // it is in use: the remote screen does not come by itself any more
    shell.used = false;
    if (what != ASK_NOTHING) news = true;
    switch (what) {
    case ASK_NOTHING: break;
    case ASK_SERVER:
        wish = ASKED;
        picked = true;
        remote_go_to(&listed[shell.row]);
        break;
    case ASK_LOOK: remote.look = true; break;
    case ASK_PICTURE: wish = ASKED; break;
    case ASK_PANEL: turn_stats(NULL); break;
    }
}

static void send_key(void *ctx, uint32_t keysym, bool down)
{
    (void)ctx;
    if (now() < quiet) {
        if (down) input_let_go();                              // else it would count as soon as it repeats
    } else if (there) {
        answer(shell_key(&shell, &desk, keysym, down));
    } else if (controls()) {
        remote_key(keysym, down);
    }
}

static void send_pointer(void *ctx, int x, int y, int buttons)
{
    (void)ctx;
    muted &= buttons;
    if (now() < quiet) muted |= buttons;
    buttons &= ~muted;
    if (there) {
        int now_x, now_y, down;
        shell.pointer = input_pointer(&now_x, &now_y, &down);  // false: it was unplugged, and that is no click
        answer(shell_pointer(&shell, &desk, x, y, buttons));
    } else if (controls()) {
        tell_server(x, y, buttons);
    }
}

static void to_desktop(void *ctx)                              // Ctrl+Alt+D
{
    (void)ctx;
    wish = STAY;
    if (!drawn) return;
    let_go();
    quiet = 0;
    drawn = false;
    news = true;
    say("back to the desktop");
}

// ---- once a second

static void look_at_network(void)
{
    static struct net old = { .index = -1 };
    struct net *n = &remote.net;
    net_state(n);
    if (n->index != old.index || n->cable != old.cable || strcmp(n->address, old.address)) {
        if (!*n->card) say("network: no card");
        else say("network: %s, %s %s, address %s", n->card, n->wifi ? "Wi-Fi" : "cable", n->cable ? "in" : "out", *n->address ? n->address : "none");
    }
    old = *n;
    remote.go = !*conf->error && n->cable && *n->address;
    if (conf->desktop && remote.go && !searches(conf) && !remote.seen_count && !remote.nobody) remote.look = true;     // there may be others
}

static void look_at_monitor(void)
{
    static bool none;
    if (screen.px && !screen_lost(&screen)) return;
    if (screen.px) say("the monitor or its driver changed");
    screen_close(&screen);
    if (screen_open(&screen, conf->resolution)) {
        if (!none) say("no monitor yet");
        none = true;
        there = false;
        return;
    }
    none = false;
    say("monitor: %s", screen.what);
    if (screen.w != monitor.w || screen.h != monitor.h) {
        free(still.px);
        free(behind.px);
        still.px = behind.px = NULL;
        shell_start(&shell, screen.w, screen.h);
    }
    monitor = (struct canvas){ screen.px, screen.w, screen.h };
    begun = false;
    news = shell.all = true;
    fit();
    if (shows_all()) show_all();
}

static void every_second(void)
{
    static double then;
    static unsigned long long bytes;
    const unsigned long long all = remote_received();
    rate = (all - bytes) / ((now() - then) * 1000 + 1);
    then = now();
    bytes = all;
    look_at_network();
    remote_watch();
    look_at_monitor();
    if (screen.px) input_scan(screen.w, screen.h);
    if (stats) measure();
    if (stats && shows_all()) {
        const struct rect r = panel();
        screen_show(&screen, r.x, r.y, r.w, r.h);
    }
    news = true;
}

int view(const struct config *c)
{
    struct input_events on = { .key = send_key, .pointer = send_pointer, .stats = turn_stats, .desk = to_desktop };
    conf = c;
    stats = c->stats;
    wish = c->desktop ? STAY : COMES;
    signal(SIGPIPE, SIG_IGN);
    gcry_check_version(NULL);                                  // libvncclient uses it for passwords, but does not start it
    gcry_control(GCRYCTL_INITIALIZATION_FINISHED, 0);
    if (*c->error) say("%s", c->error);
    if (ioctl(0, KDSETMODE, KD_GRAPHICS)) say("not on a text console (%s): it may write over the picture", strerror(errno));
    bell = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    my_turn();
    began = now();
    set_up = starting = !*c->error;
    look_at_monitor();
    if (starting && screen.px) move();                         // the cat first: the rest may take a second
    if (input_init(c->keyboard, on)) {
        static struct config changed;
        changed = *c;
        if (!*changed.error) snprintf(changed.error, sizeof changed.error, "vnc.txt: there is no keyboard \"%s\"", c->keyboard);
        conf = &changed;
        say("%s", changed.error);
        if (input_init("us", on)) return 1;
    }
    remote_start(conf);
    for (double second = 0, painted = 0, moved = 0;;) {
        if (now() >= second) {
            every_second();
            second = now() + 1;
        }
        look_at_remote();
        if (!drawn && news && screen.px) waiting();
        int x, y, buttons;
        if (there && shell.pointer && !input_pointer(&x, &y, &buttons)) {              // the mouse was unplugged
            shell.pointer = false;
            shell_pointer(&shell, &desk, x, y, shell.buttons);
            shell.moved = true;
        }
        double until = second;
        if (there && (shell.changed || shell.moved)) {
            if (now() >= painted + 0.015) {                    // a hand is faster than any monitor
                if (shell.changed) paint();
                else move();
                painted = now();
            } else {
                until = painted + 0.015;
            }
        }
        if (!drawn && screen.px && (starting || (there && desk_busy(&desk)))) {
            if (now() >= moved + 0.05) {
                move();
                moved = now();
            }
            if (moved + 0.05 < until) until = moved + 0.05;
        }
        struct pollfd p[33] = { { .fd = bell, .events = POLLIN } };
        const int inputs = input_poll(p + 1, 32), ms = (until - now()) * 1000 + 1;
        your_turn();
        poll(p, inputs + 1, ms > 0 ? ms : 0);
        my_turn();
        eventfd_t rung;
        if (p[0].revents) eventfd_read(bell, &rung), news = true;
        input_read(p + 1, inputs);
    }
}
