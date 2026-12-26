// The monitor. On a real Pi: the DRM/KMS driver, 32 bits a pixel, in the monitor's own mode. Where there is no such driver,
// as on QEMU's raspi3b: the framebuffer device. The rest of the program only draws into "px".
#include "vnc-boot.h"
#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#include <xf86drm.h>
#include <xf86drmMode.h>
#include <zlib.h>

#define FONT "/usr/share/consolefonts/Uni2-TerminusBold32x16.psf.gz"

static int ready(struct screen *s)
{
    s->px = calloc((size_t)s->w * s->h, sizeof *s->px);
    if (!s->px) return screen_close(s), -1;
    screen_show(s, 0, 0, s->w, s->h);
    return 0;
}

// ---- DRM/KMS

static bool pick_mode(const drmModeConnector *c, const char *resolution, drmModeModeInfo *mode)
{
    int w = 0, h = 0, best = -1;
    sscanf(resolution, "%dx%d", &w, &h);
    for (int i = 0; i < c->count_modes; i++)                   // the first one of a size is the fastest
        if (w && c->modes[i].hdisplay == w && c->modes[i].vdisplay == h) { best = i; break; }
    if (w && best < 0) say("the monitor has no mode %s; using its own choice", resolution);
    for (int i = 0; best < 0 && i < c->count_modes; i++)
        if (c->modes[i].type & DRM_MODE_TYPE_PREFERRED) best = i;
    if (best < 0) best = 0;
    // A 4K monitor means 33 MB for every full picture, too much for a Pi to draw smoothly. The monitor enlarges Full HD itself.
    if (!w && c->modes[best].hdisplay > 1920)
        for (int i = 0; i < c->count_modes; i++)
            if (c->modes[i].hdisplay == 1920 && c->modes[i].vdisplay == 1080) { best = i; break; }
    if (best >= c->count_modes) return false;
    *mode = c->modes[best];
    return true;
}

static uint32_t pick_crtc(int fd, const drmModeRes *res, const drmModeConnector *c)
{
    for (int e = 0; e < c->count_encoders; e++) {
        drmModeEncoder *enc = drmModeGetEncoder(fd, c->encoders[e]);
        if (!enc) continue;
        uint32_t possible = enc->possible_crtcs, now_used = enc->crtc_id;
        drmModeFreeEncoder(enc);
        if (now_used) return now_used;
        for (int i = 0; i < res->count_crtcs; i++)
            if (possible & 1u << i) return res->crtcs[i];
    }
    return 0;
}

static unsigned long long monitor_id(const drmModeConnector *c)   // changes when a cable is pulled or another monitor comes
{
    unsigned long long id = c->connector_id * 1000003ull + (c->connection == DRM_MODE_CONNECTED);
    for (int i = 0; i < c->count_modes; i++)
        id = id * 31 + c->modes[i].hdisplay * 7919ull + c->modes[i].vdisplay * 31ull + c->modes[i].vrefresh;
    return id;
}

static int open_kms_card(struct screen *s, int fd, const char *resolution, bool *is_kms)
{
    uint64_t can = 0;
    drmModeRes *res = drmModeGetResources(fd);
    if (!res) return -1;                                       // a graphics processor without a monitor port, like v3d
    if (!res->count_connectors || drmGetCap(fd, DRM_CAP_DUMB_BUFFER, &can) || !can) return drmModeFreeResources(res), -1;
    *is_kms = true;
    drmModeModeInfo mode;
    s->crtc = 0;
    for (int i = 0; i < res->count_connectors && !s->crtc; i++) {
        drmModeConnector *c = drmModeGetConnector(fd, res->connectors[i]);
        if (c && c->connection == DRM_MODE_CONNECTED && c->count_modes && pick_mode(c, resolution, &mode)) {
            s->connector = c->connector_id;
            s->crtc = pick_crtc(fd, res, c);
            s->id = monitor_id(c);
        }
        drmModeFreeConnector(c);
    }
    drmModeFreeResources(res);
    if (!s->crtc) return -1;

    uint32_t handle, pitch;
    uint64_t size, offset;
    if (drmModeCreateDumbBuffer(fd, mode.hdisplay, mode.vdisplay, 32, 0, &handle, &pitch, &size)) return -1;
    s->dumb = handle;
    s->size = size;
    s->pitch = pitch;
    if (drmModeAddFB(fd, mode.hdisplay, mode.vdisplay, 24, 32, pitch, handle, &s->fb) ||
        drmModeMapDumbBuffer(fd, handle, &offset) ||
        (s->mem = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, offset)) == MAP_FAILED) {
        s->mem = NULL;
        return -1;
    }
    memset(s->mem, 0, size);
    if (drmModeSetCrtc(fd, s->crtc, s->fb, 0, 0, &s->connector, 1, &mode)) {
        say("cannot set the monitor to %dx%d: %s", mode.hdisplay, mode.vdisplay, strerror(errno));
        return -1;
    }
    drmVersion *v = drmGetVersion(fd);
    snprintf(s->what, sizeof s->what, "%s (KMS), %dx%d at %d Hz, 32 bits", v ? v->name : "?", mode.hdisplay, mode.vdisplay,
             mode.vrefresh);
    drmFreeVersion(v);
    s->w = mode.hdisplay;
    s->h = mode.vdisplay;
    s->bytes = 4;
    s->red.shift = 16, s->green.shift = 8, s->blue.shift = 0;
    s->red.bits = s->green.bits = s->blue.bits = 8;
    s->kms = s->tell = true;
    return 0;
}

static int open_kms(struct screen *s, const char *resolution, bool *is_kms)
{
    for (int i = 0; i < 8; i++) {
        char path[32];
        snprintf(path, sizeof path, "/dev/dri/card%d", i);
        int fd = open(path, O_RDWR | O_CLOEXEC);
        if (fd < 0) continue;
        s->fd = fd;
        if (!open_kms_card(s, fd, resolution, is_kms)) return 0;
        screen_close(s);
    }
    return -1;
}

// ---- framebuffer device

static unsigned long long fb_id(int fd, struct fb_fix_screeninfo *fix, struct fb_var_screeninfo *var)
{
    if (ioctl(fd, FBIOGET_FSCREENINFO, fix) || ioctl(fd, FBIOGET_VSCREENINFO, var)) return 0;
    return fix->smem_start * 31ull + fix->line_length * 1000003ull + var->xres * 7919ull + var->yres * 31ull +
           var->bits_per_pixel;
}

static int open_fb(struct screen *s)
{
    struct fb_fix_screeninfo fix;
    struct fb_var_screeninfo var;
    s->fd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
    if (s->fd < 0) return -1;
    if (!(s->id = fb_id(s->fd, &fix, &var))) return screen_close(s), -1;
    if (var.bits_per_pixel != 32 && var.bits_per_pixel != 16) {
        say("%s has %u bits a pixel; this program knows 16 and 32", fix.id, var.bits_per_pixel);
        return screen_close(s), -1;
    }
    var.xoffset = var.yoffset = 0;                             // the text console may have scrolled the picture away
    ioctl(s->fd, FBIOPAN_DISPLAY, &var);
    s->size = fix.smem_len;
    s->mem = mmap(NULL, s->size, PROT_READ | PROT_WRITE, MAP_SHARED, s->fd, 0);
    if (s->mem == MAP_FAILED) {
        s->mem = NULL;
        say("cannot use %s: %s", fix.id, strerror(errno));
        return screen_close(s), -1;
    }
    s->w = var.xres;
    s->h = var.yres;
    s->pitch = fix.line_length;
    s->bytes = var.bits_per_pixel / 8;
    s->red.shift = var.red.offset, s->red.bits = var.red.length;
    s->green.shift = var.green.offset, s->green.bits = var.green.length;
    s->blue.shift = var.blue.offset, s->blue.bits = var.blue.length;
    snprintf(s->what, sizeof s->what, "%.16s (framebuffer), %dx%d, %u bits", fix.id, s->w, s->h, var.bits_per_pixel);
    return 0;
}

// ---- either of them

int screen_open(struct screen *s, const char *resolution)
{
    bool is_kms = false;
    *s = (struct screen){ .fd = -1 };
    if (!open_kms(s, resolution, &is_kms)) return ready(s);
    if (is_kms) return -1;                                     // the driver is there, but no monitor is
    return open_fb(s) ? -1 : ready(s);
}

void screen_close(struct screen *s)
{
    if (s->mem) munmap(s->mem, s->size);
    if (s->fb) drmModeRmFB(s->fd, s->fb);
    if (s->dumb) drmModeDestroyDumbBuffer(s->fd, s->dumb);
    if (s->fd >= 0) close(s->fd);
    free(s->px);
    *s = (struct screen){ .fd = -1 };
}

bool screen_lost(struct screen *s)
{
    if (s->kms) {
        drmModeConnector *c = drmModeGetConnectorCurrent(s->fd, s->connector);   // what the driver knows, without asking the monitor
        bool lost = !c || monitor_id(c) != s->id;
        drmModeFreeConnector(c);
        return lost;
    }
    // On a Pi the firmware's framebuffer comes first and the real driver takes its place some seconds later
    struct fb_fix_screeninfo fix;
    struct fb_var_screeninfo var;
    int fd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
    unsigned long long id = fd < 0 ? 0 : fb_id(fd, &fix, &var);
    if (fd >= 0) close(fd);
    if (id != s->id) return true;
    for (int i = 0; i < 8; i++) {
        char path[32];
        snprintf(path, sizeof path, "/dev/dri/card%d", i);
        if ((fd = open(path, O_RDWR | O_CLOEXEC)) < 0) continue;
        drmModeRes *res = drmModeGetResources(fd);
        bool kms = res && res->count_connectors;
        drmModeFreeResources(res);
        close(fd);
        if (kms) return true;
    }
    return false;
}

void screen_show(struct screen *s, int x, int y, int w, int h)
{
    if (x < 0) w += x, x = 0;
    if (y < 0) h += y, y = 0;
    if (x + w > s->w) w = s->w - x;
    if (y + h > s->h) h = s->h - y;
    if (w <= 0 || h <= 0) return;
    bool same = s->bytes == 4 && s->red.shift == 16 && s->green.shift == 8 && s->blue.shift == 0;
    for (int j = y; j < y + h; j++) {
        const uint32_t *from = s->px + (size_t)j * s->w + x;
        uint8_t *to = s->mem + (size_t)j * s->pitch + (size_t)x * s->bytes;
        if (same) {
            memcpy(to, from, (size_t)w * 4);
            continue;
        }
        for (int i = 0; i < w; i++) {
            uint32_t p = from[i];
            uint32_t v = (p >> 16 & 255) >> (8 - s->red.bits) << s->red.shift |
                         (p >> 8 & 255) >> (8 - s->green.bits) << s->green.shift |
                         (p & 255) >> (8 - s->blue.bits) << s->blue.shift;
            if (s->bytes == 4) ((uint32_t *)to)[i] = v;
            else ((uint16_t *)to)[i] = v;
        }
    }
    if (s->tell) {
        drmModeClip clip = { x, y, x + w, y + h };
        if (drmModeDirtyFB(s->fd, s->fb, &clip, 1) && errno != EAGAIN) s->tell = false;   // most drivers do not need it
    }
}

// ---- text, for the time without a picture

static struct { int w, h, bytes, count; uint8_t *glyphs; } font;

static void font_load(void)                                    // PSF2, as setfont(8) uses it
{
    struct { uint8_t magic[4]; uint32_t version, header, flags, count, bytes, h, w; } head;
    gzFile f = gzopen(FONT, "rb");
    if (!f || gzread(f, &head, sizeof head) != sizeof head || memcmp(head.magic, "\x72\xb5\x4a\x86", 4)) {
        say("cannot read the font " FONT);
        exit(1);
    }
    font.w = head.w, font.h = head.h, font.bytes = head.bytes, font.count = head.count;
    font.glyphs = malloc((size_t)head.count * head.bytes);
    gzseek(f, head.header, SEEK_SET);
    if (gzread(f, font.glyphs, head.count * head.bytes) != (int)(head.count * head.bytes)) {
        say("the font " FONT " is too short");
        exit(1);
    }
    gzclose(f);
}

static void text(struct screen *s, int left, int y, int size, uint32_t color, const char *t)      // left -1: in the middle
{
    if (left < 0) left = (s->w - (int)strlen(t) * font.w * size) / 2;
    for (; *t; t++, left += font.w * size) {
        unsigned char ch = *t;
        const uint8_t *g = font.glyphs + (size_t)(ch >= 32 && ch < 127 ? ch : '?') * font.bytes;
        for (int j = 0; j < font.h * size; j++)
            for (int i = 0; i < font.w * size; i++) {
                int gx = i / size, gy = j / size, px = left + i, py = y + j;
                if (g[gy * ((font.w + 7) / 8) + gx / 8] & 0x80 >> gx % 8 && px >= 0 && px < s->w && py >= 0 && py < s->h)
                    s->px[(size_t)py * s->w + px] = color;
            }
    }
}

void screen_message(struct screen *s, const char *title, const char *const *lines, int count)
{
    if (!font.glyphs) font_load();
    int size = s->h >= 1400 ? 2 : 1, line = font.h * size;
    size_t longest = strlen(title);
    for (int i = 0; i < count; i++) if (strlen(lines[i]) > longest) longest = strlen(lines[i]);
    while (size > 1 && (int)longest * font.w * size > s->w) size--, line = font.h * size;
    for (int i = 0; i < s->w * s->h; i++) s->px[i] = 0x10151c;
    int y = (s->h - line * (count * 5 / 4 + 3)) / 2;
    text(s, -1, y, size, 0xffffff, title);
    y += line * 5 / 2;
    for (int i = 0; i < count; i++, y += line * 5 / 4) text(s, -1, y, size, 0x9fb3c8, lines[i]);
}

struct rect screen_panel(struct screen *s, int columns, const char *const *lines, int count)
{
    if (!font.glyphs) font_load();
    struct rect r = { .w = (columns + 1) * font.w, .h = count * font.h + font.w };
    r.x = s->w > r.w ? s->w - r.w : 0;
    for (int y = 0; y < r.h && y < s->h; y++)
        for (int x = r.x; x < r.x + r.w && x < s->w; x++) s->px[(size_t)y * s->w + x] = 0x10151c;
    for (int i = 0; i < count; i++) text(s, r.x + font.w / 2, font.w / 2 + i * font.h, 1, 0xffffff, lines[i]);
    return r;
}
