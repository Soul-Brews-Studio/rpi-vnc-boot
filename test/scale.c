// Drawing only what changed must give exactly the same screen as drawing everything, and a flat colour must stay that colour.
#include "../src/scale.c"
#include <stdio.h>

static uint32_t noise(void) { return (uint32_t)rand() * 2654435761u & 0xffffff; }

int main(void)
{
    const int size[][4] = { { 1280, 720, 1280, 720 }, { 1920, 1080, 1280, 720 }, { 2560, 1440, 1280, 720 }, { 800, 600, 1280, 720 },
                            { 3840, 2160, 1920, 1080 }, { 1366, 768, 1920, 1080 }, { 1, 1, 100, 50 }, { 5000, 10, 640, 480 },
                            { 3, 2000, 640, 480 }, { 1279, 719, 1280, 720 } };
    int failed = 0;
    for (size_t t = 0; t < sizeof size / sizeof *size; t++) {
        int sw = size[t][0], sh = size[t][1];
        struct scale s = { 0 };
        scale_init(&s, sw, sh, size[t][2], size[t][3]);
        size_t src_size = (size_t)sw * sh, dst_size = (size_t)s.dw * s.dh, bad = 0;
        uint32_t *src = malloc(src_size * 4), *part = malloc(dst_size * 4), *all = malloc(dst_size * 4);
        for (size_t i = 0; i < src_size; i++) src[i] = 0x7f3aff;
        scale_draw(&s, src, all, s.dw, (struct rect){ 0, 0, sw, sh });
        for (size_t i = 0; i < dst_size; i++) bad += all[i] != 0x7f3aff;
        for (size_t i = 0; i < src_size; i++) src[i] = noise();
        scale_draw(&s, src, part, s.dw, (struct rect){ 0, 0, sw, sh });
        for (int n = 0; n < 60; n++) {
            struct rect r = { rand() % sw, rand() % sh, 1 + rand() % 200, 1 + rand() % 200 };   // may reach over the edge
            for (int y = r.y; y < r.y + r.h && y < sh; y++)
                for (int x = r.x; x < r.x + r.w && x < sw; x++) src[(size_t)y * sw + x] = noise();
            scale_draw(&s, src, part, s.dw, r);
        }
        scale_draw(&s, src, all, s.dw, (struct rect){ 0, 0, sw, sh });
        for (size_t i = 0; i < dst_size; i++) bad += part[i] != all[i];
        printf("%s scale %dx%d to %dx%d: %zu wrong pixels\n", bad ? "FAILED" : "ok", sw, sh, s.dw, s.dh, bad);
        failed += bad > 0;
        free(src), free(part), free(all), scale_free(&s);
    }
    return failed > 0;
}
