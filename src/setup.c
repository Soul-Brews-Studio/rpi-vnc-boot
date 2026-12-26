// Runs as root before the network starts: turns vnc.txt into settings for dhcpcd, and allows SSH if, and only if, somebody
// put a key on the boot partition. Everything goes to /run, so the card always decides, and removing a file undoes it.
#include "vnc-boot.h"
#include <errno.h>
#include <fcntl.h>
#include <gcrypt.h>
#include <glob.h>
#include <linux/rfkill.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#define KEYS "/boot/firmware/authorized_keys"
#define RUN "/run/vnc-boot"

static FILE *create(const char *path)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    FILE *f = fd < 0 ? NULL : fdopen(fd, "w");
    if (!f) say("cannot write %s: %s", path, strerror(errno));
    return f;
}

// Raspberry Pi OS keeps every radio off until somebody allows it. This allows Wi-Fi, also for a card that appears later.
static void radio_on(void)
{
    struct rfkill_event all = { .type = RFKILL_TYPE_WLAN, .op = RFKILL_OP_CHANGE_ALL };
    int fd = open("/dev/rfkill", O_WRONLY | O_CLOEXEC);
    if (fd < 0 || write(fd, &all, RFKILL_EVENT_SIZE_V1) < 0) say("wifi: cannot switch the radio on: %s", strerror(errno));
    if (fd >= 0) close(fd);
}

// The key itself, as wpa_passphrase(8) makes it: between quotes, wpa_supplicant cuts a password at a # that comes after a "
static int wifi_key(FILE *f, const char *name, const char *password)
{
    unsigned char key[32];
    if (strlen(password) == 64) return fputs(password, f) < 0;
    gcry_check_version(NULL);
    if (gcry_kdf_derive(password, strlen(password), GCRY_KDF_PBKDF2, GCRY_MD_SHA1, name, strlen(name), 4096, sizeof key, key)) return 1;
    for (size_t i = 0; i < sizeof key; i++) fprintf(f, "%02x", key[i]);
    return 0;
}

static int wireless(const struct config *c)
{
    if (!*c->wifi || *c->error) {
        say("wifi: off, vnc.txt names none");
        return 0;
    }
    FILE *f = create(WIFI_SETTINGS);
    if (!f) return 1;
    fprintf(f, "country=%s\nnetwork={\n\tscan_ssid=1\n\tssid=", c->wifi_country);
    for (const char *p = c->wifi; *p; p++) fprintf(f, "%02x", (unsigned char)*p);   // in hex any name is safe
    fputs(*c->wifi_password ? "\n\tkey_mgmt=WPA-PSK WPA-PSK-SHA256\n\tieee80211w=1\n\tpsk=" : "\n\tkey_mgmt=NONE", f);
    int failed = *c->wifi_password && wifi_key(f, c->wifi, c->wifi_password);
    fputs("\n}\n", f);
    if (fclose(f) || failed) return say("wifi: cannot write its settings"), 1;
    radio_on();
    say("wifi: \"%s\", country %s%s", c->wifi, c->wifi_country, *c->wifi_password ? "" : ", without a password");
    return system("systemctl start --no-block vnc-boot-wifi.service") ? 1 : 0;
}

static int network(const struct config *c)
{
    FILE *f = create(RUN "/dhcpcd.conf");
    if (!f) return 1;
    bool radio = *c->wifi && !*c->error;
    fprintf(f, "allowinterfaces eth* en* usb*%s\n", radio ? " wlan0" : "");
    fputs("ipv4only\nnoarp\nnodelay\nduid\npersistent\n"
          "option domain_name_servers, domain_name, routers\n", f);
    if (*c->error || !strcasecmp(c->address, "dhcp")) {
        say("network: address from DHCP");
    } else {
        if (radio) fputs("interface wlan0\n", f);              // the fixed address is for one card: the Wi-Fi, if it is used
        fprintf(f, "static ip_address=%s\n", c->address);
        if (*c->gateway) fprintf(f, "static routers=%s\n", c->gateway);
        if (*c->dns) fprintf(f, "static domain_name_servers=%s\n", c->dns);
        say("network: fixed address %s", c->address);
    }
    return fclose(f) ? 1 : 0;
}

static int ssh(void)
{
    char line[4096];
    int keys = 0;
    FILE *from = fopen(KEYS, "r");
    if (!from) {
        say("ssh: off, there is no authorized_keys file on the boot partition");
        return 0;
    }
    FILE *to = create(RUN "/authorized_keys");
    if (!to) return fclose(from), 1;
    while (fgets(line, sizeof line, from)) {
        line[strcspn(line, "\r\n")] = 0;
        fprintf(to, "%s\n", line);
        keys += *line && *line != '#';
    }
    fclose(from);
    if (fclose(to)) return 1;
    if (!keys) {
        say("ssh: off, authorized_keys is empty");
        return 0;
    }
    glob_t g;
    if (glob("/etc/ssh/ssh_host_*_key", 0, NULL, &g) && system("ssh-keygen -q -A")) return 1;
    say("ssh: on, for root with %d key%s and no password", keys, keys == 1 ? "" : "s");
    return system("systemctl start --no-block ssh.service") ? 1 : 0;
}

int setup(const struct config *c)
{
    if (*c->error) say("%s", c->error);
    if (mkdir(RUN, 0755) && errno != EEXIST) return say("cannot make " RUN ": %s", strerror(errno)), 1;
    int failed = network(c);
    failed |= wireless(c);
    return ssh() || failed;
}
