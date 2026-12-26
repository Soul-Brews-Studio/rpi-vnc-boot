// Fits the server's picture into the monitor and keeps its shape. Bigger: linear interpolation. Smaller: every source pixel
// counts, so that small text stays readable. Same size: a plain copy.
#include "vnc-boot.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

// For each pixel of the target: the first source pixel, and "taps" weights that add up to 256.
static void axis_init(struct axis *a, int src, int dst)
{
    double step = (double)src / dst, reach = step > 1 ? step : 1;
    a->src = src;
    a->dst = dst;
    a->taps = (int)ceil(2 * reach) + 1;
    if (a->taps > src) a->taps = src;
    a->first = calloc(dst, sizeof *a->first);
    a->weight = calloc((size_t)dst * a->taps, sizeof *a->weight);
    for (int i = 0; i < dst; i++) {
        double center = (i + 0.5) * step - 0.5, sum = 0, w[a->taps];
        int first = (int)ceil(center - reach);
        if (first > src - a->taps) first = src - a->taps;
        if (first < 0) first = 0;
        a->first[i] = first;
        for (int t = 0; t < a->taps; t++) {
            double far = fabs(first + t - center) / reach;
            sum += w[t] = far < 1 ? 1 - far : 0;
        }
        int left = 256, most = 0;
        for (int t = 0; t < a->taps; t++) {
            a->weight[i * a->taps + t] = (int)(w[t] / sum * 256 + 0.5);
            left -= a->weight[i * a->taps + t];
            if (w[t] > w[most]) most = t;
        }
        a->weight[i * a->taps + most] += left;   // exactly 256, so that a flat colour stays the same colour
    }
}

void scale_init(struct scale *s, int sw, int sh, int max_w, int max_h)
{
    scale_free(s);
    s->sw = sw;
    s->sh = sh;
    if ((long)sw * max_h > (long)sh * max_w) s->dw = max_w, s->dh = (int)((long)sh * max_w / sw);
    else s->dh = max_h, s->dw = (int)((long)sw * max_h / sh);
    if (s->dw < 1) s->dw = 1;
    if (s->dh < 1) s->dh = 1;
    axis_init(&s->x, sw, s->dw);
    axis_init(&s->y, sh, s->dh);
    s->row = malloc((size_t)s->dw * (s->y.taps + 1) * sizeof *s->row);
}

void scale_free(struct scale *s)
{
    free(s->x.first), free(s->x.weight), free(s->y.first), free(s->y.weight), free(s->row);
    *s = (struct scale){ 0 };
}

// Which target pixels use a source pixel from..to
static void touched(const struct axis *a, int from, int to, int *start, int *end)
{
    double step = (double)a->src / a->dst;
    int i = (int)(from / step) - a->taps - 2, j = (int)(to / step) + a->taps + 2;
    if (i < 0) i = 0;
    if (j > a->dst) j = a->dst;
    while (i < j && a->first[i] + a->taps <= from) i++;
    while (j > i && a->first[j - 1] >= to) j--;
    *start = i;
    *end = j;
}

// Red and blue are added up together in one number, 16 bits apart: 255 * 256 still fits below the next one.
static inline uint32_t mix(const uint32_t *p, int stride, const uint16_t *w, int taps)
{
    uint32_t rb = 0x00800080, g = 0x80;
    for (int t = 0; t < taps; t++, p += stride) {
        rb += (*p & 0xff00ff) * w[t];
        g += (*p >> 8 & 0xff) * w[t];
    }
    return (rb >> 8 & 0xff00ff) | (g & 0xff00);
}

struct rect scale_draw(struct scale *s, const uint32_t *src, uint32_t *dst, int stride, struct rect r)
{
    if (r.x < 0) r.w += r.x, r.x = 0;
    if (r.y < 0) r.h += r.y, r.y = 0;
    if (r.x + r.w > s->sw) r.w = s->sw - r.x;
    if (r.y + r.h > s->sh) r.h = s->sh - r.y;
    if (r.w <= 0 || r.h <= 0) return (struct rect){ 0 };
    if (s->sw == s->dw && s->sh == s->dh) {
        for (int y = r.y; y < r.y + r.h; y++)
            memcpy(dst + (size_t)y * stride + r.x, src + (size_t)y * s->sw + r.x, r.w * sizeof *dst);
        return r;
    }
    int x0, x1, y0, y1, have = -1;                             // "have": the source rows up to here are in s->row
    touched(&s->x, r.x, r.x + r.w, &x0, &x1);
    touched(&s->y, r.y, r.y + r.h, &y0, &y1);
    int taps = s->y.taps, ring = taps + 1;
    for (int y = y0; y < y1; y++) {
        int first = s->y.first[y];
        for (int sy = have < first ? first : have + 1; sy < first + taps; sy++) {
            uint32_t *row = s->row + (size_t)(sy % ring) * s->dw;
            const uint32_t *line = src + (size_t)sy * s->sw;
            for (int x = x0; x < x1; x++)
                row[x] = mix(line + s->x.first[x], 1, s->x.weight + (size_t)x * s->x.taps, s->x.taps);
            have = sy;
        }
        const uint16_t *w = s->y.weight + (size_t)y * taps;
        uint32_t *out = dst + (size_t)y * stride;
        const uint32_t *rows[taps];
        for (int t = 0; t < taps; t++) rows[t] = s->row + (size_t)((first + t) % ring) * s->dw;
        for (int x = x0; x < x1; x++) {
            uint32_t rb = 0x00800080, g = 0x80;
            for (int t = 0; t < taps; t++) {
                rb += (rows[t][x] & 0xff00ff) * w[t];
                g += (rows[t][x] >> 8 & 0xff) * w[t];
            }
            out[x] = (rb >> 8 & 0xff00ff) | (g & 0xff00);
        }
    }
    return (struct rect){ x0, y0, x1 - x0, y1 - y0 };
}
