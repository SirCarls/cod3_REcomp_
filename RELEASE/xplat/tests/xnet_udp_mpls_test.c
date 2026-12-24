/* xnet_udp_mpls_test: the layer's hooks for the internet list protocol (MPLS), between two processes on 127.0.0.1,
 * with a stand-in for the MPLS service (introductions and relay channels over plain UDP control messages). The parent
 * plays the joiner and starts a copy of itself as the host. One check per rule of the MPLS integration
 * (W/mp-listserver/BRO-INTEGRATION.md):
 *   A. pinned key: an invite with the wrong key gets the host's HELLO refused (no fallback), never connected;
 *   B. punch: the introduction binds only the expected key; HELLO and frames go through the host socket; connected
 *      only after a frame opens; a relay channel that opens and closes while the direct path works changes nothing;
 *   C. relay: frames go only through the channel, keyed by channel; game sends over XNET_UDP_RELAY_MAX_DATA are
 *      refused (never split); junk, a frame without the magic, an unknown channel, an oversize frame and a replay
 *      are refused; a closed channel leaves the member unreachable but not dropped.
 * Linux and Windows (Wine). [waw-decomp/bro1-native1] 2026-12-15. Project code, MIT. */
#include "xplat/xnet_udp.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <time.h>

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h>
#include <process.h>
#include <windows.h>
typedef SOCKET raw_sock;
static void sleep_ms(int ms) { Sleep((DWORD)ms); }
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <unistd.h>
typedef int raw_sock;
extern char **environ;
static void sleep_ms(int ms) { struct timespec t = {ms / 1000, (long)(ms % 1000) * 1000000L}; nanosleep(&t, NULL); }
#endif

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: FAILED %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

#define BUILD "xnet-mpls-test 1"
#define RELAY_CHANNEL 7u

/* ports from a base: host game, host MPLS socket, host relay; joiner game, joiner MPLS socket, joiner relay */
static uint16_t base_port;
#define HOST_GAME (base_port)
#define HOST_HS ((uint16_t)(base_port + 1))
#define HOST_RELAY ((uint16_t)(base_port + 2))
#define JOIN_GAME ((uint16_t)(base_port + 3))
#define JOIN_HS ((uint16_t)(base_port + 4))
#define JOIN_RELAY ((uint16_t)(base_port + 5))

static void make_dir(const char *path)
{
#if defined(_WIN32)
    CreateDirectoryA(path, NULL);
#else
    mkdir(path, 0700);
#endif
}

static int start_layer(const char *key_dir)
{
    xnet_udp_config cfg;

    make_dir(key_dir);
    memset(&cfg, 0, sizeof cfg);
    cfg.interface_ip = "127.0.0.1";
    cfg.lan_only = 0;
    cfg.key_dir = key_dir;
    cfg.build_id = BUILD;
    return xnet_udp_startup(&cfg);
}

/* ---- the service stand-in: a plain UDP socket for relay traffic, control messages on the MPLS host socket ---- */
typedef struct side {
    int hosting;
    xnet_udp_socket *hs;        /* the layer's host socket, where MPLS (and punched group frames) live */
    raw_sock relay;             /* our end of the "relay server" */
    uint16_t peer_hs, peer_relay;
    uint8_t my_key[32];
    uint8_t last_relayed[XNET_UDP_RELAY_MAX_FRAME];   /* the last frame the relay brought us: replayed in C */
    int last_relayed_len;
    int bye;
} side;

static side me;

static raw_sock raw_open(uint16_t port)
{
    raw_sock r = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in sa;

    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
    sa.sin_addr.s_addr = htonl(0x7F000001u);
    bind(r, (struct sockaddr *)&sa, sizeof sa);
    return r;
}

static void raw_close(raw_sock r)
{
#if defined(_WIN32)
    closesocket(r);
#else
    close(r);
#endif
}

static void raw_send(raw_sock r, const void *d, size_t n, uint16_t port)
{
    struct sockaddr_in sa;

    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_port = htons(port);
    sa.sin_addr.s_addr = htonl(0x7F000001u);
    sendto(r, (const char *)d, (int)n, 0, (struct sockaddr *)&sa, sizeof sa);
}

static int raw_recv(raw_sock r, uint8_t *buf, size_t size)
{
    fd_set set;
    struct timeval tv = {0, 0};

    FD_ZERO(&set);
    FD_SET(r, &set);
    if (select((int)r + 1, &set, NULL, NULL, &tv) <= 0)
        return -1;
    return (int)recv(r, (char *)buf, (int)size, 0);
}

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static xnet_udp_addr loop_addr(uint16_t port)
{
    xnet_udp_addr a;

    a.ip = htonl(0x7F000001u);
    a.port = port;
    return a;
}

/* transport callbacks: what mpls_xnet does with mpls_node_punch / relay_open / relay_send */
static int fake_reach(void *user, const uint8_t peer_key[32], int relay)
{
    uint8_t msg[3 + 4 + 32];

    (void)user;
    (void)peer_key;
    if (relay) {
        memcpy(msg, "ROP", 3);
        put32(msg + 3, RELAY_CHANNEL);
        memcpy(msg + 7, me.my_key, 32);
        raw_send(me.relay, msg, sizeof msg, me.peer_relay);
    } else {
        xnet_udp_addr to = loop_addr(me.peer_hs);

        memcpy(msg, "PNC", 3);
        memcpy(msg + 3, me.my_key, 32);
        xnet_udp_send(me.hs, msg, 35, &to);
    }
    return 0;
}

static int fake_relay_send(void *user, uint32_t channel, const void *frame, size_t size)
{
    uint8_t msg[7 + XNET_UDP_RELAY_MAX_FRAME];

    (void)user;
    CHECK(size <= XNET_UDP_RELAY_MAX_FRAME);    /* the layer never hands the relay more than it can carry */
    if (size > XNET_UDP_RELAY_MAX_FRAME)
        return -1;
    memcpy(msg, "RLY", 3);
    put32(msg + 3, channel);
    memcpy(msg + 7, frame, size);
    raw_send(me.relay, msg, 7 + size, me.peer_relay);
    return 0;
}

/* the service's side of one pump: the host socket's datagrams and the relay's */
static void fake_pump(void)
{
    uint8_t buf[2048];
    xnet_udp_addr from;
    int n;

    while ((n = xnet_udp_recv(me.hs, buf, sizeof buf, &from, 0)) >= 0) {
        if (n >= 3 && !memcmp(buf, "XNG", 3))
            xnet_udp_group_input(&from, buf, (size_t)n);
        else if (n == 35 && !memcmp(buf, "PNC", 3)) {
            xnet_udp_group_punched(&from, buf + 3);
            if (me.hosting) {           /* the service introduces both ends: the host answers the punch */
                uint8_t msg[35];

                memcpy(msg, "PNC", 3);
                memcpy(msg + 3, me.my_key, 32);
                xnet_udp_send(me.hs, msg, sizeof msg, &from);
            }
        }
    }
    while ((n = raw_recv(me.relay, buf, sizeof buf)) >= 0) {
        if (n == 39 && !memcmp(buf, "ROP", 3)) {
            CHECK(xnet_udp_group_relay_open(get32(buf + 3), buf + 7) == XNET_UDP_OK);
            if (me.hosting) {
                uint8_t msg[39];

                memcpy(msg, "ROP", 3);
                put32(msg + 3, get32(buf + 3));
                memcpy(msg + 7, me.my_key, 32);
                raw_send(me.relay, msg, sizeof msg, me.peer_relay);
            }
        } else if (n > 7 && !memcmp(buf, "RLY", 3)) {
            memcpy(me.last_relayed, buf + 7, (size_t)n - 7);
            me.last_relayed_len = n - 7;
            xnet_udp_group_relay_data(get32(buf + 3), buf + 7, (size_t)n - 7);
        } else if (n == 4 && !memcmp(buf, "BYE!", 4))
            me.bye = 1;
    }
}

static int start_side(const char *key_dir, int hosting)
{
    xnet_udp_group_transport tr;
    uint8_t secret[32];

    memset(&me, 0, sizeof me);
    me.hosting = hosting;
    CHECK(start_layer(key_dir) == XNET_UDP_OK);
    CHECK(xnet_udp_host_open(hosting ? HOST_HS : JOIN_HS, &me.hs) == XNET_UDP_OK);
    me.relay = raw_open(hosting ? HOST_RELAY : JOIN_RELAY);
    me.peer_hs = hosting ? JOIN_HS : HOST_HS;
    me.peer_relay = hosting ? JOIN_RELAY : HOST_RELAY;
    CHECK(xnet_udp_group_identity(me.my_key, secret) == XNET_UDP_OK);
    memset(secret, 0, sizeof secret);
    memset(&tr, 0, sizeof tr);
    tr.reach = fake_reach;
    tr.relay_send = fake_relay_send;
    xnet_udp_group_set_transport(&tr, me.hs);
    return 0;
}

static void stop_side(void)
{
    xnet_udp_group_set_transport(NULL, NULL);
    xnet_udp_close(me.hs);
    raw_close(me.relay);
    xnet_udp_cleanup();
}

/* ---- the host: echoes its game's payloads until the joiner says BYE! (or 40 s) ---- */
static int run_host(const char *key_dir, const char *invite_file)
{
    xnet_udp_socket *s;
    xnet_udp_stats st;
    char invite[XNET_UDP_INVITE_SIZE];
    uint8_t buf[2048];
    int got = 0, i;
    FILE *f;

    start_side(key_dir, 1);
    CHECK(xnet_udp_open(XNET_UDP_PLAIN, &s) == 0);
    CHECK(xnet_udp_bind(s, HOST_GAME) == 0);
    CHECK(xnet_udp_group_host("list.example:27950", invite, sizeof invite) == XNET_UDP_OK);
    CHECK(strlen(invite) == XNET_UDP_INVITE_SIZE - 1 && !strncmp(invite, "XNG1-", 5));
    f = fopen(invite_file, "w");
    CHECK(f != NULL);
    if (f) {
        fputs(invite, f);
        fclose(f);
    }
    for (i = 0; i < 4000 && !me.bye; i++) {
        xnet_udp_addr from;
        int n;

        fake_pump();
        xnet_udp_pump();
        n = xnet_udp_recv(s, buf, sizeof buf - 1, &from, 10);
        if (n >= 0) {
            buf[n] = 0;
            if ((ntohl(from.ip) & XNET_UDP_STANDIN_MASK) != XNET_UDP_STANDIN_NET || strncmp((char *)buf, "mpls ping", 9)) {
                fprintf(stderr, "host: the game saw something it mustn't: %d bytes\n", n);
                failures++;
            } else {
                got++;
                CHECK(xnet_udp_send(s, buf, (size_t)n, &from) == XNET_UDP_OK);
            }
        }
    }
    xnet_udp_get_stats(&st);
    printf("host: game got %d payloads; relayed %llu; dropped auth %llu replay %llu\n", got,
           (unsigned long long)st.relayed, (unsigned long long)st.dropped_auth, (unsigned long long)st.dropped_replay);
    CHECK(me.bye);
    CHECK(got >= 12);       /* 6 punched + 6 relayed (one of them the 1058-byte one) */
    CHECK(st.relayed > 0);
    xnet_udp_close(s);
    stop_side();
    return failures ? 1 : 0;
}

/* pings `want` echoes through the stand-in; returns how many came */
static int ping(xnet_udp_socket *s, const xnet_udp_addr *to, int want, int tries)
{
    uint8_t buf[2048];
    int i, echoes = 0, round = 0;

    for (i = 0; i < tries && echoes < want; i++) {
        xnet_udp_addr from;
        char msg[40];
        int n, len = snprintf(msg, sizeof msg, "mpls ping %d", round);

        if (i % 5 == 0) {
            xnet_udp_send(s, msg, (size_t)len, to);
            round++;
        }
        fake_pump();
        xnet_udp_pump();
        n = xnet_udp_recv(s, buf, sizeof buf, &from, 20);
        if (n > 0 && from.ip == to->ip && !strncmp((char *)buf, "mpls ping", 9))
            echoes++;
    }
    return echoes;
}

static void run_for(int ms)
{
    int i;

    for (i = 0; i < ms / 10; i++) {
        fake_pump();
        xnet_udp_pump();
        sleep_ms(10);
    }
}

static int run_joiner(const char *self, const char *key_dir)
{
    char host_keys[600], invite_file[700], base_text[16], invite[XNET_UDP_INVITE_SIZE + 40], wrong[160];
    xnet_udp_socket *s;
    xnet_udp_group_config gc;
    xnet_udp_addr host_standin;
    xnet_udp_member_info info;
    xnet_udp_stats st0, st1;
    uint8_t stranger_key[32], big[XNET_UDP_RELAY_MAX_DATA + 1], junk[200];
    int i, rc = -1;
    FILE *f;
#if defined(_WIN32)
    intptr_t child;
#else
    pid_t child;
#endif

    snprintf(base_text, sizeof base_text, "%u", base_port);
    snprintf(host_keys, sizeof host_keys, "%s-host", key_dir);
    snprintf(invite_file, sizeof invite_file, "%s-invite.txt", key_dir);
    remove(invite_file);
    {
        char *argv[] = {(char *)self, (char *)"--host", base_text, host_keys, invite_file, NULL};
#if defined(_WIN32)
        child = _spawnv(_P_NOWAIT, self, (const char *const *)argv);
        CHECK(child != -1);
#else
        CHECK(posix_spawn(&child, self, NULL, NULL, argv, environ) == 0);
#endif
    }
    invite[0] = 0;
    for (i = 0; i < 100 && !invite[0]; i++) {
        sleep_ms(100);
        if ((f = fopen(invite_file, "r")) != NULL) {
            if (!fgets(invite, sizeof invite, f))
                invite[0] = 0;
            fclose(f);
        }
    }
    CHECK(strlen(invite) == XNET_UDP_INVITE_SIZE - 1);

    start_side(key_dir, 0);
    CHECK(xnet_udp_open(XNET_UDP_PLAIN, &s) == 0);
    CHECK(xnet_udp_bind(s, JOIN_GAME) == 0);
    host_standin.ip = htonl(XNET_UDP_STANDIN_NET | 1u);
    host_standin.port = HOST_GAME;
    for (i = 0; i < 32; i++)
        stranger_key[i] = (uint8_t)(i * 13 + 1);

    /* malformed invites are refused */
    memset(&gc, 0, sizeof gc);
    gc.invite_code = "XNG1-1234";
    CHECK(xnet_udp_group_join(&gc) == XNET_UDP_EINVAL);
    gc.invite_code = "XNG2-0000000000000000000000000000000000000000000000000000000000000000";
    CHECK(xnet_udp_group_join(&gc) == XNET_UDP_EINVAL);

    /* A. the wrong key at the right address: the host's HELLO is refused, nothing connects */
    snprintf(wrong, sizeof wrong, "XNG1-%s@127.0.0.1:%u", "0102030405060708091011121314151617181920212223242526272829303132",
             (unsigned)HOST_GAME);
    gc.invite_code = wrong;
    CHECK(xnet_udp_group_join(&gc) == XNET_UDP_OK);
    xnet_udp_get_stats(&st0);
    CHECK(ping(s, &host_standin, 1, 60) == 0);
    xnet_udp_get_stats(&st1);
    CHECK(st1.dropped_auth > st0.dropped_auth);
    CHECK(xnet_udp_connect_status(&host_standin) == XNET_UDP_CONN_PENDING);
    CHECK(xnet_udp_group_member_info(&host_standin, &info) == XNET_UDP_OK && info.pinned && !info.confirmed);
    xnet_udp_group_leave();

    /* B. by key, through the service's punch */
    gc.invite_code = invite;
    CHECK(xnet_udp_group_join(&gc) == XNET_UDP_OK);
    {
        xnet_udp_addr nowhere = loop_addr(9);

        CHECK(xnet_udp_group_punched(&nowhere, stranger_key) == XNET_UDP_EHOSTUNREACH);   /* a key nobody expects */
        CHECK(xnet_udp_group_relay_open(9, stranger_key) == XNET_UDP_EHOSTUNREACH);
    }
    CHECK(ping(s, &host_standin, 5, 400) == 5);
    CHECK(xnet_udp_connect_status(&host_standin) == XNET_UDP_CONN_CONNECTED);
    CHECK(xnet_udp_group_member_info(&host_standin, &info) == XNET_UDP_OK && info.confirmed &&
          info.path == XNET_UDP_PATH_PUNCHED && memcmp(info.public_key, me.my_key, 32) != 0);
    /* a relay channel opening and closing while the direct path works changes nothing */
    CHECK(xnet_udp_group_relay_open(5, info.public_key) == XNET_UDP_OK);
    CHECK(xnet_udp_group_member_info(&host_standin, &info) == XNET_UDP_OK && info.path == XNET_UDP_PATH_PUNCHED);
    xnet_udp_group_relay_closed(5);
    CHECK(xnet_udp_connect_status(&host_standin) == XNET_UDP_CONN_CONNECTED);
    CHECK(ping(s, &host_standin, 1, 100) == 1);
    xnet_udp_group_leave();
    run_for(300);           /* the BYE arrives; the host's slot frees */

    /* C. relay only */
    gc.relay = 1;
    CHECK(xnet_udp_group_join(&gc) == XNET_UDP_OK);
    CHECK(ping(s, &host_standin, 5, 400) == 5);
    CHECK(xnet_udp_group_member_info(&host_standin, &info) == XNET_UDP_OK && info.confirmed &&
          info.path == XNET_UDP_PATH_RELAY);
    /* never split: one byte over the relay's room is refused; exactly the room goes */
    memset(big, 'b', sizeof big);
    memcpy(big, "mpls ping big", 13);
    CHECK(xnet_udp_send(s, big, sizeof big, &host_standin) == XNET_UDP_EMSGSIZE);
    CHECK(xnet_udp_send(s, big, sizeof big - 1, &host_standin) == XNET_UDP_OK);
    {
        uint8_t buf[2048];
        int got = 0;

        for (i = 0; i < 100 && !got; i++) {
            xnet_udp_addr from;
            int n;

            fake_pump();
            n = xnet_udp_recv(s, buf, sizeof buf, &from, 20);
            if (n == (int)(sizeof big - 1) && !memcmp(buf, big, sizeof big - 1))
                got = 1;
        }
        CHECK(got);
    }
    /* what the relay hands over is checked like a direct frame */
    xnet_udp_get_stats(&st0);
    for (i = 0; i < (int)sizeof junk; i++)
        junk[i] = (uint8_t)(i * 29 + 3);
    memcpy(junk, "XNG", 3);
    junk[3] = 1;
    junk[4] = 2;
    CHECK(xnet_udp_group_relay_data(RELAY_CHANNEL, junk, 100) == XNET_UDP_OK);            /* refused inside */
    CHECK(xnet_udp_group_relay_data(RELAY_CHANNEL, "ABCDEFGH", 8) == XNET_UDP_EHOSTUNREACH); /* no magic */
    CHECK(xnet_udp_group_relay_data(99, junk, 100) == XNET_UDP_EHOSTUNREACH);              /* unknown channel */
    {
        uint8_t over[XNET_UDP_RELAY_MAX_FRAME + 1];

        memset(over, 0, sizeof over);
        memcpy(over, "XNG", 3);
        CHECK(xnet_udp_group_relay_data(RELAY_CHANNEL, over, sizeof over) == XNET_UDP_EHOSTUNREACH);
    }
    CHECK(me.last_relayed_len > 0);
    xnet_udp_group_relay_data(RELAY_CHANNEL, me.last_relayed, (size_t)me.last_relayed_len);   /* a replay */
    xnet_udp_get_stats(&st1);
    CHECK(st1.dropped_auth >= st0.dropped_auth + 4);
    CHECK(st1.dropped_replay >= st0.dropped_replay + 1);
    {
        uint8_t buf[256];
        xnet_udp_addr from;

        CHECK(xnet_udp_recv(s, buf, sizeof buf, &from, 0) < 0);      /* none of it reached the game */
    }
    /* the channel closes: no path left, but the member isn't dropped */
    xnet_udp_group_relay_closed(RELAY_CHANNEL);
    CHECK(xnet_udp_send(s, "mpls ping x", 11, &host_standin) == XNET_UDP_ENETUNREACH);
    CHECK(xnet_udp_connect_status(&host_standin) == XNET_UDP_CONN_CONNECTED);
    xnet_udp_group_leave();

    raw_send(me.relay, "BYE!", 4, me.peer_relay);
    xnet_udp_close(s);
    stop_side();

#if defined(_WIN32)
    {
        int status = -1;

        _cwait(&status, child, 0);
        rc = status;
    }
#else
    {
        int status = 0;

        waitpid(child, &status, 0);
        rc = WIFEXITED(status) ? WEXITSTATUS(status) : 99;
    }
#endif
    CHECK(rc == 0);
    remove(invite_file);
    printf("joiner: host exit %d\n", rc);
    return failures ? 1 : 0;
}

int main(int argc, char **argv)
{
    char keys[512];
    int r;

    if (argc == 5 && !strcmp(argv[1], "--host")) {
        base_port = (uint16_t)atoi(argv[2]);
        return run_host(argv[3], argv[4]);
    }
    srand((unsigned)time(NULL) ^ (unsigned)(uintptr_t)&keys);
    base_port = (uint16_t)(43000 + (unsigned)(rand() % 400) * 8);
    snprintf(keys, sizeof keys, "%s", argc > 1 ? argv[1] : "xnet_mpls_keys");
    r = run_joiner(argv[0], keys);
    printf("%s\n", r ? "xnet_udp_mpls_test: FAILED" : "xnet_udp_mpls_test: passed");
    return r;
}
