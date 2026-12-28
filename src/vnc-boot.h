// vnc-boot: the one program a Pi with this image runs. It finds a VNC server on the network and shows it on the whole screen. Until then,
// and whenever somebody wants it, the monitor shows the desktop of Cat Lab OS.
#pragma once
#include <poll.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "desktop.h"           // src/core of https://github.com/Soul-Brews-Studio/rpi-vnc-baremetal: how the desktop looks, and what a click does

#define SETTINGS "/boot/firmware/vnc.txt"

double now(void);                                                       // seconds since power-on
void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));   // one line for the log, with that time

// ---- config.c: vnc.txt on the boot partition

struct config {
    char server[128];          // name or address; "find" looks for one on the network, "find NAME" for that one
    int port;
    bool view_only, stats, desktop;
    char user[64], password[64];
    char address[64], gateway[64], dns[128];
    char wifi[33], wifi_password[65], wifi_country[3];   // no name: only the cable
    char resolution[16];
    char keyboard[64];
    char start[256];
    char error[200];           // the first thing in the file that makes no sense, in words for the screen
};
void config_read(struct config *c, const char *path);

// ---- setup.c: what root does before the network starts

int setup(const struct config *c);

// ---- wifi.c: the wireless network, as root

#define WIFI_SETTINGS "/run/vnc-boot/wifi.conf"
#define WIFI_STATE "/run/vnc-boot/wifi"
int wifi(void);

// ---- net.c: the cable or the Wi-Fi, and our address

struct net {
    bool wired, radio;         // this Pi has a wired network card, a Wi-Fi card. A Pi 3 A+ has no wired one
    bool wifi;                 // it is the Wi-Fi card we use
    bool cable;                // ... and we are in its Wi-Fi; or there is a cable with something at the other end
    bool off;                  // Linux has not switched it on yet, so nobody knows whether there is a cable
    int index;                 // of the card, for multicast
    char card[16], address[46];
};
void net_state(struct net *n);
bool net_still_ours(int sock);                                 // does this Pi still have the address that this connection began with?

// ---- find.c: VNC servers that announce themselves (mDNS, "_rfb._tcp")

int find_servers(struct found *list, int max, const struct net *n, int ms);
void plain(char *text);                                          // takes out what a terminal would obey: others write into our log with their names

// ---- screen.c: the monitor

struct screen {
    int w, h;
    uint32_t *px;              // the picture as it should be: w * h pixels, 0x00RRGGBB
    char what[96];             // the driver and its mode, for the log
    // the device behind it
    int fd, pitch, bytes;      // bytes for each pixel
    uint8_t *mem;
    size_t size;
    struct { int shift, bits; } red, green, blue;
    bool kms, tell;            // a DRM/KMS driver; and one that wants to be told what changed
    uint32_t connector, crtc, fb, dumb;
    unsigned long long id;     // tells one device or mode from another
};
int screen_open(struct screen *s, const char *resolution);       // 0, or -1 as long as there is no monitor
bool screen_lost(struct screen *s);                              // another driver or monitor has taken its place
void screen_close(struct screen *s);
void screen_show(struct screen *s, int x, int y, int w, int h);  // this part of px is new

// ---- stats.c: how busy this Pi is

void memory(long *total, long *available);                        // in kB
void stats_read(struct load *l);                                  // all but the rate, since the last call

// ---- scale.c: the server's picture in the size of the monitor

struct axis { int src, dst, taps; int *first; uint16_t *weight; };
struct scale { int sw, sh, dw, dh; struct axis x, y; uint32_t *row; };
void scale_init(struct scale *s, int sw, int sh, int max_w, int max_h);
void scale_free(struct scale *s);
// draws what the source rectangle changes, and says where that was
struct rect scale_draw(struct scale *s, const uint32_t *src, uint32_t *dst, int dst_stride, struct rect r);

// ---- input.c: keyboards, mice and touchscreens

struct input_events {
    void (*key)(void *ctx, uint32_t keysym, bool down);
    void (*pointer)(void *ctx, int x, int y, int buttons);       // x, y on the monitor; buttons as VNC counts them
    void (*stats)(void *ctx);                                    // Ctrl+Alt+S; it is not sent as a key
    void (*desk)(void *ctx);                                     // Ctrl+Alt+D, the same
    void *ctx;
};
int input_init(const char *layout, struct input_events ev);
bool input_pointer(int *x, int *y);                              // where it is. false: nobody has moved one yet, or it was unplugged
// The monitor changes, so keys and buttons are for somebody else. First: all that is down goes up, and does nothing until it is pressed again.
void input_let_go(void);
// Then, when the new picture is there: what goes down in the next SECONDS counts for nobody, as it was meant for the picture before. Only Shift,
// Ctrl and Alt count, and they do when they are down already: the next key may need them.
void input_go_on(double seconds);
void input_scan(int w, int h);                                   // opens what was plugged in since the last call
int input_poll(struct pollfd *p, int max);
void input_read(const struct pollfd *p, int count);

// ---- remote.c: the server. Its own thread finds it, logs in, and puts what comes into a picture in memory

#define SERVERS 16                                                // that the desktop can list
struct remote {                                                   // only who has the turn may touch it
    // what the main loop asks for
    struct net net;                // the network as it is now
    bool go;                       // there is an address, and nothing is wrong in vnc.txt: find a server and stay with it
    bool look;                     // ask for all servers, and say who is there: somebody wants to see a list
    struct found pick, last;       // the server that somebody has clicked on, port 0: none; and the one that we had, if none announces itself
    bool another;                  // pick or home is not the one that it is busy with
    double retry;                  // not before that
    // what it says
    struct found home, chosen;     // the one that vnc.txt names, port 0: none, or its address is not known yet; the one that it tries
    struct found seen[SERVERS];    // who has announced himself
    int seen_count;
    bool nobody;                   // it has asked, and nobody was there
    char server[160], reason[200]; // whom we show, or try to; why there is no picture
    double since;                  // it is logged in, or it waits
    bool ready, complete;          // it is logged in; all of its picture is there
    char name[80];                 // what this computer calls itself
    int w, h;                      // the size of its screen
    const uint32_t *picture;       // w * h pixels
    bool failed;                   // an attempt was in vain. The main loop puts it back to false
};
extern struct remote remote;

// Two or three threads take turns. They wait in a row: nobody who has just had his turn is next again
void my_turn(void);
void your_turn(void);

bool searches(const struct config *c);                            // vnc.txt says "find" or "find NAME"
void remote_start(const struct config *c);
void remote_go_to(const struct found *f);                         // that server now, and not the one before
void remote_watch(void);                                          // once a second: ends a connection that no longer works
unsigned long long remote_received(void);                         // bytes, since the start
void remote_key(uint32_t keysym, bool down);
void remote_pointer(int x, int y, int buttons);                   // on its own screen
bool same_server(const struct found *a, const struct found *b);

// ---- view.c: the main loop has the monitor, the desktop, the keyboard and the mouse

int view(const struct config *c);
void view_news(void);                                             // something in "remote" has changed: it looks at once, and not only in a second
void view_resized(void);                                          // in one's turn: the picture is another one now, and not complete
void view_pixels(struct rect r);                                  // in one's turn: these are new
