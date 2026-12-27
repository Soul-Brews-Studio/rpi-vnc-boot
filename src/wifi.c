// Runs wpa_supplicant as root, passes its log on, and leaves one line for the waiting screen: why there is no Wi-Fi.
#include "vnc-boot.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define LOOKING "Looking for it. Is it near, does it allow WPA2? Or correct wifi in vnc.txt on the SD card"

static void state(const char *text)
{
    static char last[100] = "?";
    if (!strcmp(text, last)) return;
    snprintf(last, sizeof last, "%s", text);
    FILE *f = fopen(WIFI_STATE ".new", "w");                    // whole or not at all: the viewer reads it at any time
    if (!f) return;
    fprintf(f, "%s\n", text);
    if (!fclose(f)) rename(WIFI_STATE ".new", WIFI_STATE);
}

int wifi(void)
{
    char line[600];
    umask(022);
    for (bool told = false; access("/sys/class/net/wlan0", F_OK); told = true) {   // it may come late, or never
        if (!told) say("wifi: there is no card yet");
        sleep(1);
    }
    if (system("iw dev wlan0 set power_save off")) say("wifi: it goes on saving power");   // which makes a remote screen stutter
    state(LOOKING);
    bool in = false;
    FILE *p = popen("exec wpa_supplicant -D nl80211 -i wlan0 -c " WIFI_SETTINGS " 2>&1", "r");
    if (!p) return 1;
    while (fgets(line, sizeof line, p)) {
        line[strcspn(line, "\r\n")] = 0;
        say("wifi: %s", line);
        if (strstr(line, "CTRL-EVENT-CONNECTED")) state("Connected"), in = true;
        else if (strstr(line, "reason=WRONG_KEY")) state("The password is wrong. Correct wifi_password in vnc.txt on the SD card");
        else if (strstr(line, "CTRL-EVENT-SSID-TEMP-DISABLED")) state("It refuses this Pi. Is the password right?");
        else if (in && strstr(line, "CTRL-EVENT-DISCONNECTED")) state(LOOKING), in = false;
    }
    return pclose(p) ? 1 : 0;
}
