// vnc-boot: the one program a Pi with this image runs. It finds a VNC server on the network and shows it on the whole screen.
#pragma once
#include <poll.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SETTINGS "/boot/firmware/vnc.txt"

double now(void);                                                       // seconds since power-on
void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));   // one line for the log, with that time

// ---- config.c: vnc.txt on the boot partition

struct config {
    char server[128];          // name or address; "find" looks for one on the network, "find NAME" for that one
    int port;
    bool view_only, stats;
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
    int index;                 // of the card, for multicast
    char card[16], address[46];
};
void net_state(struct net *n);
bool net_still_ours(int sock);                                 // does this Pi still have the address that this connection began with?

// ---- find.c: VNC servers that announce themselves (mDNS, "_rfb._tcp")

struct found { char name[64], host[46]; int port; };
int find_servers(struct found *list, int max, const struct net *n, int ms);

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
// These two draw into px only; screen_show() brings it to the monitor
void screen_message(struct screen *s, const char *title, const char *const *lines, int count);
struct rect { int x, y, w, h; };
struct rect screen_panel(struct screen *s, int columns, const char *const *lines, int count);    // top right; says where that is

// ---- stats.c: how busy this Pi is

#define STATS_LINES 3
#define STATS_WIDTH 22
void memory(long *total, long *available);                        // in kB
void stats_read(char lines[STATS_LINES][STATS_WIDTH + 1]);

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
    void *ctx;
};
int input_init(const char *layout, struct input_events ev);
void input_scan(int w, int h);                                   // opens what was plugged in since the last call
int input_poll(struct pollfd *p, int max);
void input_read(const struct pollfd *p, int count);

// ---- view.c

int view(const struct config *c);
