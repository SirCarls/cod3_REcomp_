/* xnet_udp_group_test: a direct-connect group between two processes on 127.0.0.1 (the layer is one per process).
 * Run with no arguments, it starts a copy of itself as the host and plays the joiner:
 *   1. the joiner reaches the host only through the host's stand-in address (10.88.0.n), and the host sees the
 *      joiner as a stand-in too; payloads round-trip intact, sealed both ways (nothing plain crosses);
 *   2. a stranger (a plain UDP socket, not the layer) is refused: a HELLO from another build, a HELLO answer nobody
 *      asked for, junk "XNG" frames, none answered and none reaching the host's game; then a member made by hand
 *      (raw socket + the crypto calls) sends a sealed frame twice (one echo only), sends its recorded HELLO again
 *      (answered, but the session and its replay window aren't reset) and a frame with a flipped bit (refused);
 *   3. leaving sends BYE and the host drops the member.
 * The host exits 0 only if its game saw exactly the joiner's payloads and its counters show the refusals.
 * Linux and Windows (Wine). [waw-decomp/bro1-native1] 2026-12-15. Project code, MIT. */
#include "xplat/xnet_udp.h"
#include "../src/xnet_udp_crypto.h"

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

#define HOST_PORT_BASE 41000
#define PING "group ping %d"

static void make_dir(const char *path)
{
#if defined(_WIN32)
    CreateDirectoryA(path, NULL);
#else
    mkdir(path, 0700);
#endif
}

static int start_layer(const char *key_dir, const char *build)
{
    xnet_udp_config cfg;

    make_dir(key_dir);
    memset(&cfg, 0, sizeof cfg);
    cfg.interface_ip = "127.0.0.1";
    cfg.lan_only = 0;       /* the group alone must keep strangers' frames out, without the LAN filter's help */
    cfg.key_dir = key_dir;
    cfg.build_id = build;
    return xnet_udp_startup(&cfg);
}

/* ---- the host: echoes what its game receives, back to the sender, for up to 20 s or until the member leaves ---- */
static int run_host(uint16_t port, const char *key_dir)
{
    xnet_udp_socket *s;
    xnet_udp_stats st;
    char invite[8];
    int got = 0, i, joined_seen = 0;
    uint8_t buf[2048];

    CHECK(start_layer(key_dir, "xnet-group-test 1") == XNET_UDP_OK);
    CHECK(xnet_udp_open(XNET_UDP_PLAIN, &s) == 0);
    CHECK(xnet_udp_bind(s, port) == 0);
    CHECK(xnet_udp_group_host(NULL, invite, sizeof invite) == XNET_UDP_OK);
    CHECK(xnet_udp_group_host("meet.example", invite, sizeof invite) == XNET_UDP_ENOTREADY);
    for (i = 0; i < 2000; i++) {
        xnet_udp_addr from;
        int n = xnet_udp_recv(s, buf, sizeof buf - 1, &from, 10);

        xnet_udp_pump();
        if (n >= 0) {
            buf[n] = 0;
            /* only the joiner's payloads, only from a stand-in */
            if ((ntohl(from.ip) & XNET_UDP_STANDIN_MASK) != XNET_UDP_STANDIN_NET ||
                strncmp((char *)buf, "group ping", 10) != 0) {
                fprintf(stderr, "host: the game saw something it mustn't: %d bytes from %08X\n", n, (unsigned)ntohl(from.ip));
                failures++;
            } else {
                got++;
                joined_seen = 1;
                CHECK(xnet_udp_send(s, buf, (size_t)n, &from) == XNET_UDP_OK);
            }
        }
        if (joined_seen) {
            xnet_udp_addr who = {htonl(XNET_UDP_STANDIN_NET | 1u), 0};

            if (xnet_udp_connect_status(&who) == XNET_UDP_CONN_LOST)
                break;          /* BYE arrived: the member is gone */
        }
    }
    xnet_udp_get_stats(&st);
    printf("host: game got %d payloads; dropped auth %llu replay %llu filter %llu size %llu flood %llu\n", got,
           (unsigned long long)st.dropped_auth, (unsigned long long)st.dropped_replay,
           (unsigned long long)st.dropped_filter, (unsigned long long)st.dropped_size,
           (unsigned long long)st.dropped_flood);
    CHECK(got >= 5);
    CHECK(i < 2000);                    /* left through BYE, not the time limit */
    CHECK(st.dropped_auth >= 6);        /* wrong build, unasked answer, 3 junk frames, the flipped bit */
    CHECK(st.dropped_replay >= 2);      /* the hand-made member's frame sent twice more */
    xnet_udp_close(s);
    xnet_udp_cleanup();
    return failures ? 1 : 0;
}

/* ---- a stranger's raw socket, outside the layer ---- */
static raw_sock raw_open(void)
{
    raw_sock r = socket(AF_INET, SOCK_DGRAM, 0);
    struct sockaddr_in sa;

    memset(&sa, 0, sizeof sa);
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(0x7F000001u);
    bind(r, (struct sockaddr *)&sa, sizeof sa);
    return r;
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

/* A second member done by hand (a raw socket plus the crypto calls), so the test can send exact bytes twice. */
typedef struct manual_member {
    raw_sock r;
    xnet_crypto_identity me;
    xnet_crypto_session session;
    uint8_t salt[XNET_CRYPTO_SALT];
} manual_member;

static int raw_recv(raw_sock r, uint8_t *buf, size_t size, int wait_ms)
{
    fd_set set;
    struct timeval tv;

    FD_ZERO(&set);
    FD_SET(r, &set);
    tv.tv_sec = wait_ms / 1000;
    tv.tv_usec = (wait_ms % 1000) * 1000;
    if (select((int)r + 1, &set, NULL, NULL, &tv) <= 0)
        return -1;
    return (int)recv(r, (char *)buf, (int)size, 0);
}

static size_t manual_hello(manual_member *m, uint8_t out[XNET_HELLO_SIZE])
{
    xnet_hello h;

    memset(&h, 0, sizeof h);
    memcpy(h.public_key, m->me.public_key, XNET_CRYPTO_KEY);
    memcpy(h.salt, m->salt, XNET_CRYPTO_SALT);
    snprintf(h.build, sizeof h.build, "%s", "xnet-group-test 1");
    return xnet_hello_encode(&h, out, XNET_HELLO_SIZE);
}

/* inner payload: destination port u16, source port u16 (little end first), then the game's bytes */
static size_t manual_seal(manual_member *m, uint16_t dst, const char *text, uint8_t *out, size_t out_size)
{
    uint8_t inner[64];
    size_t n = strlen(text);

    inner[0] = (uint8_t)dst;
    inner[1] = (uint8_t)(dst >> 8);
    inner[2] = 0x34;
    inner[3] = 0x12;
    memcpy(inner + 4, text, n);
    return xnet_crypto_seal(&m->session, XNET_CRYPTO_DATA, inner, 4 + n, out, out_size);
}

/* waits for the host's sealed echo of `text`; returns 1 if it came */
static int manual_echo(manual_member *m, const char *text)
{
    uint8_t pkt[1500], body[1500];
    int k;

    for (k = 0; k < 20; k++) {
        int n = raw_recv(m->r, pkt, sizeof pkt, 50), type = 0, got;

        if (n <= 0)
            continue;
        got = xnet_crypto_open(&m->session, pkt, (size_t)n, &type, body, sizeof body);
        if (got >= 4 && type == XNET_CRYPTO_DATA && (size_t)got - 4 == strlen(text) &&
            !memcmp(body + 4, text, strlen(text)) && body[0] == 0x34 && body[1] == 0x12)
            return 1;
    }
    return 0;
}

static int run_joiner(const char *self, const char *key_dir)
{
    uint16_t port = (uint16_t)(HOST_PORT_BASE + (unsigned)(rand() % 500));
    char port_text[16], host_keys[600];
    xnet_udp_socket *s;
    xnet_udp_group_config gc;
    xnet_udp_addr host_standin;
    char direct[32];
    int i, round = 0, echoes = 0, rc = -1;
    uint8_t buf[2048];
#if defined(_WIN32)
    intptr_t child;
#else
    pid_t child;
#endif

    snprintf(port_text, sizeof port_text, "%u", port);
    snprintf(host_keys, sizeof host_keys, "%s-host", key_dir);
    {
        char *argv[] = {(char *)self, (char *)"--host", port_text, host_keys, NULL};
#if defined(_WIN32)
        child = _spawnv(_P_NOWAIT, self, (const char *const *)argv);
        CHECK(child != -1);
#else
        CHECK(posix_spawn(&child, self, NULL, NULL, argv, environ) == 0);
#endif
    }
    sleep_ms(500);

    CHECK(start_layer(key_dir, "xnet-group-test 1") == XNET_UDP_OK);
    CHECK(xnet_udp_open(XNET_UDP_PLAIN, &s) == 0);
    CHECK(xnet_udp_bind(s, (uint16_t)(port + 1)) == 0);
    memset(&gc, 0, sizeof gc);
    snprintf(direct, sizeof direct, "127.0.0.1:%u", port);
    gc.direct = direct;
    CHECK(xnet_udp_group_join(&gc) == XNET_UDP_OK);
    host_standin.ip = htonl(XNET_UDP_STANDIN_NET | 1u);
    host_standin.port = port;
    CHECK(xnet_udp_connect(&host_standin) == XNET_UDP_OK);

    /* 1. ping through the stand-in until 5 echoes come back (the first sends say HELLO and are dropped) */
    for (i = 0; i < 400 && echoes < 5; i++) {
        xnet_udp_addr from;
        char msg[32];
        int n, len = snprintf(msg, sizeof msg, PING, round);

        if (i % 5 == 0) {
            CHECK(xnet_udp_send(s, msg, (size_t)len, &host_standin) == XNET_UDP_OK);
            round++;
        }
        n = xnet_udp_recv(s, buf, sizeof buf - 1, &from, 20);
        xnet_udp_pump();
        if (n > 0) {
            buf[n] = 0;
            CHECK(from.ip == host_standin.ip && from.port == port);
            CHECK(!strncmp((char *)buf, "group ping", 10));
            echoes++;
        }
    }
    CHECK(echoes == 5);
    CHECK(xnet_udp_connect_status(&host_standin) == XNET_UDP_CONN_CONNECTED);

    /* 2. a stranger, then a hand-made member that sends exact bytes twice */
    {
        raw_sock r = raw_open();
        uint8_t hello[XNET_HELLO_SIZE], junk[200], answer[256], frame1[200], frame2[200];
        size_t f1, f2;
        manual_member mm;
        xnet_hello h;
        char keys2[600];
        int k, n;

        /* a well-formed HELLO from another build */
        memset(hello, 0, sizeof hello);
        memcpy(hello, "XNG", 3);
        hello[3] = 1;   /* version */
        hello[4] = 1;   /* HELLO */
        for (k = 0; k < 32; k++)
            hello[6 + k] = (uint8_t)(k * 7 + 9);
        memcpy(hello + 54, "other build", 11);
        raw_send(r, hello, sizeof hello, port);
        /* an answer nobody asked for, right build */
        memset(hello + 54, 0, 32);
        memcpy(hello + 54, "xnet-group-test 1", 17);
        hello[5] = 1;
        raw_send(r, hello, sizeof hello, port);
        /* junk XNG frames of several sizes */
        for (k = 0; k < (int)sizeof junk; k++)
            junk[k] = (uint8_t)(k * 31 + 5);
        memcpy(junk, "XNG", 3);
        junk[3] = 1;
        junk[4] = 2;
        raw_send(r, junk, 86, port);
        raw_send(r, junk, 60, port);
        raw_send(r, junk, sizeof junk, port);
        CHECK(raw_recv(r, answer, sizeof answer, 300) < 0);     /* none of that got an answer */

        /* the hand-made member: HELLO, the host's answer, a session */
        memset(&mm, 0, sizeof mm);
        mm.r = r;
        snprintf(keys2, sizeof keys2, "%s-manual", key_dir);
        make_dir(keys2);
        CHECK(xnet_crypto_identity_load(keys2, &mm.me) == 0);
        xnet_crypto_salt(mm.salt);
        CHECK(manual_hello(&mm, hello) == XNET_HELLO_SIZE);
        raw_send(r, hello, sizeof hello, port);
        n = raw_recv(r, answer, sizeof answer, 1000);
        CHECK(n == (int)XNET_HELLO_SIZE && xnet_hello_decode(answer, (size_t)n, &h) && h.reply == 1);
        CHECK(xnet_crypto_session_start(&mm.session, &mm.me, h.public_key, mm.salt, h.salt) == 0);
        /* a frame, then the very same bytes again: one echo only */
        f1 = manual_seal(&mm, port, "group ping manual 1", frame1, sizeof frame1);
        CHECK(f1 > 0);
        raw_send(r, frame1, f1, port);
        CHECK(manual_echo(&mm, "group ping manual 1"));
        raw_send(r, frame1, f1, port);                          /* replay */
        CHECK(!manual_echo(&mm, "group ping manual 1"));
        /* our recorded HELLO again: answered, but the session isn't reset (the replay stays refused) */
        raw_send(r, hello, sizeof hello, port);
        n = raw_recv(r, answer, sizeof answer, 1000);
        CHECK(n == (int)XNET_HELLO_SIZE && xnet_hello_decode(answer, (size_t)n, &h) && h.reply == 1);
        raw_send(r, frame1, f1, port);
        CHECK(!manual_echo(&mm, "group ping manual 1"));
        f2 = manual_seal(&mm, port, "group ping manual 2", frame2, sizeof frame2);
        raw_send(r, frame2, f2, port);
        CHECK(manual_echo(&mm, "group ping manual 2"));         /* the same session still works */
        /* a flipped bit in a fresh frame: refused */
        f2 = manual_seal(&mm, port, "group ping manual 3", frame2, sizeof frame2);
        frame2[f2 - 3] ^= 0x10;
        raw_send(r, frame2, f2, port);
        CHECK(!manual_echo(&mm, "group ping manual 3"));
#if defined(_WIN32)
        closesocket(r);
#else
        close(r);
#endif
    }
    for (i = 0; i < 200 && echoes < 8; i++) {
        xnet_udp_addr from;
        char msg[32];
        int n, len = snprintf(msg, sizeof msg, PING, round);

        if (i % 5 == 0) {
            CHECK(xnet_udp_send(s, msg, (size_t)len, &host_standin) == XNET_UDP_OK);
            round++;
        }
        n = xnet_udp_recv(s, buf, sizeof buf - 1, &from, 20);
        xnet_udp_pump();
        if (n > 0)
            echoes++;
    }
    CHECK(echoes == 8);

    /* 3. leave: BYE */
    xnet_udp_group_leave();
    CHECK(xnet_udp_connect_status(&host_standin) == XNET_UDP_CONN_LOST);
    CHECK(xnet_udp_send(s, "x", 1, &host_standin) == XNET_UDP_EHOSTUNREACH);
    xnet_udp_close(s);
    xnet_udp_cleanup();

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
    printf("joiner: %d echoes; host exit %d\n", echoes, rc);
    return failures ? 1 : 0;
}

int main(int argc, char **argv)
{
    char keys[512];
    int r;

    if (argc == 4 && !strcmp(argv[1], "--host"))
        return run_host((uint16_t)atoi(argv[2]), argv[3]);
    srand((unsigned)time(NULL) ^ (unsigned)(uintptr_t)&keys);
    snprintf(keys, sizeof keys, "%s", argc > 1 ? argv[1] : "xnet_group_keys");
    r = run_joiner(argv[0], keys);
    printf("%s\n", r ? "xnet_udp_group_test: FAILED" : "xnet_udp_group_test: passed");
    return r;
}
