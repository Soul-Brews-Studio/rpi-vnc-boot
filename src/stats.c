// How busy this Pi is: the lines of the panel that Ctrl+Alt+S shows. Everything comes from files of the kernel.
#include "vnc-boot.h"
#include <glob.h>
#include <stdio.h>
#include <string.h>

static int percent(unsigned long long part, unsigned long long all)
{
    return !all ? 0 : part >= all ? 100 : (int)(part * 100 / all);
}

static int cpu(void)                                           // of all cores together, since the last call
{
    static unsigned long long old_busy, old_all;
    unsigned long long v[8] = { 0 }, all = 0;
    FILE *f = fopen("/proc/stat", "r");
    if (!f) return -1;
    int n = fscanf(f, "cpu %llu %llu %llu %llu %llu %llu %llu %llu", v, v + 1, v + 2, v + 3, v + 4, v + 5, v + 6, v + 7);
    fclose(f);
    if (n < 4) return -1;
    for (int i = 0; i < 8; i++) all += v[i];
    unsigned long long busy = all - v[3] - v[4];               // all but idle and waiting for the card
    int p = busy >= old_busy && all >= old_all ? percent(busy - old_busy, all - old_all) : 0;
    old_busy = busy, old_all = all;
    return p;
}

// The 3D engine of a Pi 4 or 5: the busiest of its queues since the last call. -1: this Pi's driver does not count (Pi 3, Zero 2 W)
static int gpu(void)
{
    static struct { unsigned long long time, run; } old[16];
    glob_t g;
    int most = -1;
    if (!glob("/sys/bus/platform/drivers/v3d/*/gpu_stats", 0, NULL, &g)) {
        FILE *f = fopen(g.gl_pathv[0], "r");
        char line[160];
        for (int i = -1; f && i < 16 && fgets(line, sizeof line, f); i++) {
            unsigned long long time, run;
            if (i < 0 || sscanf(line, "%*s %llu %*u %llu", &time, &run) != 2) continue;    // the first line has the names
            int p = time > old[i].time && run >= old[i].run ? percent(run - old[i].run, time - old[i].time) : 0;
            old[i].time = time, old[i].run = run;
            if (p > most) most = p;
        }
        if (f) fclose(f);
        globfree(&g);
    }
    return most;
}

void memory(long *total, long *available)
{
    char line[160];
    *total = *available = 0;
    FILE *f = fopen("/proc/meminfo", "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        sscanf(line, "MemTotal: %ld", total);
        sscanf(line, "MemAvailable: %ld", available);
    }
    fclose(f);
}

void stats_read(char lines[STATS_LINES][STATS_WIDTH + 1])
{
    int c = cpu(), g = gpu(), heat = 0;
    long total, available;
    char warm[16] = "";
    FILE *f = fopen("/sys/class/thermal/thermal_zone0/temp", "r");
    if (f) {
        if (fscanf(f, "%d", &heat) == 1) snprintf(warm, sizeof warm, "  %d C", heat / 1000);
        fclose(f);
    }
    memory(&total, &available);
    snprintf(lines[0], STATS_WIDTH + 1, "CPU %3d%%%s", c < 0 ? 0 : c, warm);
    if (g < 0) snprintf(lines[1], STATS_WIDTH + 1, "GPU  not reported");
    else snprintf(lines[1], STATS_WIDTH + 1, "GPU %3d%%", g);
    snprintf(lines[2], STATS_WIDTH + 1, "RAM %3d%%  %ld/%ld MB", percent(total - available, total), (total - available) / 1024, total / 1024);
}
