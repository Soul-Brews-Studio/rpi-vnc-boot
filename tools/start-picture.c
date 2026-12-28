// The first screen of the desktop, a kitten in ink, for the kernel of Raspberry Pi OS: it draws a picture as soon as it has a screen, long
// before our program runs. It wants a TGA file with 24 bits and at most 224 colours, puts it into the middle of the screen, and fills the
// rest with the colour of the first pixel. See https://github.com/raspberrypi/rpi-splash-screen-support
#include "desktop.h"
#include <stdio.h>
#include <stdlib.h>

int main(void)
{
    enum { W = 1280, H = 720 };                                // on a larger monitor she is smaller than our program draws her a moment later
    struct canvas c = { calloc(W * H, sizeof *c.px), W, H };
    int w = 0, h = 0;                                          // from the middle of the screen to the last pixel that is not white
    if (!c.px) return 1;
    desk_start(&c, 0, true);
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++) {
            if (c.px[y * W + x] == 0xffffff) continue;
            const int from_x = x < W / 2 ? W / 2 - x : x - W / 2 + 1, from_y = y < H / 2 ? H / 2 - y : y - H / 2 + 1;
            if (from_x > w) w = from_x;
            if (from_y > h) h = from_y;
        }
    w += 2, h += 2;                                            // a white edge
    const uint8_t head[18] = { [2] = 2, [12] = 2 * w & 255, 2 * w >> 8, 2 * h & 255, 2 * h >> 8, 24, 0x20 };              // from top to bottom
    fwrite(head, 1, sizeof head, stdout);
    for (int y = H / 2 - h; y < H / 2 + h; y++)
        for (int x = W / 2 - w; x < W / 2 + w; x++)
            for (int i = 0; i < 24; i += 8) putchar(255 - (257 - (int)(c.px[y * W + x] >> i & 255)) / 5 * 5);              // 52 shades of each colour
    return fflush(stdout) || ferror(stdout);
}
