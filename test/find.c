// The answers from the network are not to be trusted. A real one must be understood; damaged ones must do no harm (this is
// compiled with the address and undefined-behaviour checkers).
#include "../src/find.c"

double now(void) { return 0; }
void say(const char *fmt, ...) { (void)fmt; }

static size_t put(uint8_t *p, size_t at, const char *name, int type, const uint8_t *data, size_t len)
{
    at += write_name(p + at, name);
    const uint8_t head[] = { 0, type, 0x80, 1, 0, 0, 0, 120, len >> 8, len };
    memcpy(p + at, head, sizeof head);
    memcpy(p + at + sizeof head, data, len);
    return at + sizeof head + len;
}

int main(void)
{
    const char *service = "Anna's Mac v1\\.2._rfb._tcp.local", *host = "mac.local";
    uint8_t good[600] = { 0, 0, 0x84, 0, 0, 0, 0, 3 }, data[300];
    size_t size = put(good, 12, SERVICE, PTR, data, write_name(data, service));
    memcpy(data, (uint8_t[]){ 0, 0, 0, 0, 5901 >> 8, 5901 & 255 }, 6);
    size = put(good, size, service, SRV, data, 6 + write_name(data + 6, host));
    size_t without_address = size;
    size = put(good, size, host, A, (uint8_t[]){ 192, 0, 2, 20 }, 4);

    count = 0;
    answer(good, size, "192.0.2.99");
    const struct record *srv = look(SRV, service), *a = srv ? look(A, srv->to) : NULL;
    int bad = !look(PTR, SERVICE) || !a || srv->port != 5901 || strcmp(a->to, "192.0.2.20");
    printf("%s a complete answer: %s port %d\n", bad ? "FAILED" : "ok", a ? a->to : "-", srv ? srv->port : 0);

    good[7] = 2;
    count = 0;
    answer(good, without_address, "192.0.2.99");
    a = look(SENDER, host);
    bool sender = a && !look(A, host) && !strcmp(a->to, "192.0.2.99");
    printf("%s an answer without the address: the sender's, %s\n", sender ? "ok" : "FAILED", a ? a->to : "-");
    good[7] = 3;

    srand(1);
    long n = 0;
    for (; n < 3000000; n++) {
        size_t s = rand() % 3 ? size : (size_t)rand() % (size + 1);
        uint8_t *p = malloc(s ? s : 1);                        // its own block, so that one byte too far is noticed
        memcpy(p, good, s);
        for (int k = rand() % 8; k > 0 && s; k--) p[rand() % s] = rand() % 4 ? rand() : 0xc0 | rand() % 2;
        if (count > 50) count = 0;
        answer(p, s, "192.0.2.99");
        free(p);
    }
    printf("ok %ld damaged answers\n", n);

    char name[] = "Anna\u2019s\x1b[31m Mac\n\x7f\xc2\x9b" "1m \u00e9\xc2";
    plain(name);
    printf("%s a name with orders for a terminal: %s\n", strcmp(name, "Anna\u2019s [31m Mac    1m \u00e9\xc2") ? "FAILED" : "ok", name);
    return bad || !sender;
}
