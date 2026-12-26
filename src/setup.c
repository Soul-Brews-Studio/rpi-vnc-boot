// Runs as root before the network starts: turns vnc.txt into settings for dhcpcd, and allows SSH if, and only if, somebody
// put a key on the boot partition. Everything goes to /run, so the card always decides, and removing a file undoes it.
#include "vnc-boot.h"
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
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

static int network(const struct config *c)
{
    FILE *f = create(RUN "/dhcpcd.conf");
    if (!f) return 1;
    fputs("allowinterfaces eth* en* usb*\n"                    // the cable, not Wi-Fi
          "ipv4only\nnoarp\nnodelay\nduid\npersistent\n"
          "option domain_name_servers, domain_name, routers\n", f);
    if (*c->error || !strcasecmp(c->address, "dhcp")) {
        say("network: address from DHCP");
    } else {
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
    return ssh() || failed;
}
