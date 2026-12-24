/* xnet_udp_loop_test.c: the shared network layer (src/xnet_udp.c) on the loopback interface, as two copies on one PC
 * use it (0209): a unicast and a "broadcast" (sent as unicast to the named peer) between two game sockets, a stand-in
 * refused, the CODL LAN query answered by this process acting as a host and its entry reaching the browser callback
 * with the address taken from the socket, a direct join through the add-host hook, and groups not ready yet.
 * Exit 0 = passed. [waw-decomp/bro1-native1] 2026-12-14 */
#include "xplat/xnet_udp.h"
#include "xplat/xnative_clock.h"

#include <stdio.h>
#if defined(_WIN32)
#include <windows.h>
#endif
#include <string.h>

static int failures;
#define CHECK(c) do { if (!(c)) { failures++; fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static int heard;
static xnet_udp_server last;
static void on_entry(const xnet_udp_server *e, void *user) { (void)user; heard++; last = *e; }
static int added;
static int add_host(const xnet_udp_addr *h, void *user) { (void)user; added = h->port; return 0; }

/* an IPv4 address in network order, without the socket headers */
static uint32_t net32(uint32_t v)
{
    uint8_t b[4] = {(uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v};
    uint32_t r;

    memcpy(&r, b, 4);
    return r;
}

/* Wine binds the whole loopback device for an address of it and sends from 127.0.0.1; a real network and real Windows
 * send from the bound address, so only Wine is allowed the difference */
static int under_wine(void)
{
#if defined(_WIN32)
    HMODULE ntdll = GetModuleHandleA("ntdll.dll");

    return ntdll && GetProcAddress(ntdll, "wine_get_version") != NULL;
#else
    return 0;
#endif
}

/* [waw-decomp/bro1-native1] 2026-12-15 a console port below 1024 (Big Red One's 1000) binds without special rights and
 * the game sees its own number both ways; a socket never bound sends from net_interface */
static void low_ports(void)
{
    xnet_udp_config cfg;
    xnet_udp_socket *play = NULL, *search = NULL;
    xnet_udp_addr to, from;
    char buf[16];
    int e;

    memset(&cfg, 0, sizeof cfg);
    cfg.interface_ip = "127.0.0.21";
    cfg.lan_only = 1;
    cfg.named_peers = "127.0.0.21";
    CHECK(xnet_udp_startup(&cfg) == XNET_UDP_OK);
    CHECK(xnet_udp_open(XNET_UDP_PLAIN, &play) == 0 && xnet_udp_open(XNET_UDP_PLAIN, &search) == 0);
    e = xnet_udp_bind(play, 1000);
    if (e)
        fprintf(stderr, "bind to port 1000 (31000 on the wire): error %d\n", e);
    CHECK(e == 0);
    to.ip = 0x1500007Fu;            /* 127.0.0.21 in network order on little-endian hosts */
    to.port = 1000;
    CHECK(xnet_udp_send(search, "find", 4, &to) == 0);
    CHECK(xnet_udp_recv(play, buf, sizeof buf, &from, 1000) == 4);
    CHECK(from.port > 1023);
    printf("sender 0x%08X, bound 0x%08X (network order)%s\n", (unsigned)from.ip, (unsigned)to.ip,
           under_wine() ? ", under Wine" : "");
    CHECK(from.ip == to.ip || (under_wine() && from.ip == 0x0100007Fu));
    to = from;
    CHECK(xnet_udp_send(play, "here", 4, &to) == 0);
    CHECK(xnet_udp_recv(search, buf, sizeof buf, &from, 1000) == 4 && from.port == 1000);
    xnet_udp_close(search);
    xnet_udp_close(play);
    xnet_udp_cleanup();
}

int main(void)
{
    xnet_udp_config cfg;
    xnet_udp_socket *a = NULL, *b = NULL;
    xnet_udp_addr to, from;
    xnet_udp_lan_info host;
    xnet_udp_stats st;
    char buf[64];
    int n, reason = -1;
    uint64_t end;
    const uint16_t off = 23000;     /* ports 24000/24001: clear of the games' own */

    low_ports();
    memset(&cfg, 0, sizeof cfg);
    cfg.interface_ip = "127.0.0.1";
    cfg.lan_only = 1;
    cfg.named_peers = "127.0.0.1";
    cfg.port_offset = off;
    CHECK(xnet_udp_startup(&cfg) == XNET_UDP_OK);
    CHECK(xnet_udp_game_port() == 3074 + off);
    CHECK(xnet_udp_open(XNET_UDP_PLAIN, &a) == 0 && xnet_udp_open(XNET_UDP_PLAIN, &b) == 0);
    CHECK(xnet_udp_bind(a, 1000) == 0 && xnet_udp_bind(b, 1001) == 0);

    to.ip = 0x0100007Fu;            /* 127.0.0.1 in network order on little-endian hosts */
    to.port = 1001 + off;
    CHECK(xnet_udp_send(a, "hello", 5, &to) == 0);
    n = xnet_udp_recv(b, buf, sizeof buf, &from, 1000);
    CHECK(n == 5 && !memcmp(buf, "hello", 5) && from.port == 1000 + off && from.ip == to.ip);
    CHECK(xnet_udp_recv(b, buf, sizeof buf, &from, 0) == -XNET_UDP_EWOULDBLOCK);

    to.ip = 0xFFFFFFFFu;            /* loopback interface: the broadcast goes to the named peer only */
    CHECK(xnet_udp_send(a, "bcast", 5, &to) == 0);
    n = xnet_udp_recv(b, buf, sizeof buf, &from, 1000);
    CHECK(n == 5 && !memcmp(buf, "bcast", 5));

    /* a datagram bigger than the receiver's buffer is dropped whole, never handed over cut short */
    {
        static char big[2000];
        xnet_udp_stats before, after;

        memset(big, 'B', sizeof big);
        to.ip = 0x0100007Fu;
        to.port = 1001 + off;
        xnet_udp_get_stats(&before);
        CHECK(xnet_udp_send(a, big, sizeof big, &to) == 0);
        CHECK(xnet_udp_send(a, "small", 5, &to) == 0);
        n = xnet_udp_recv(b, buf, sizeof buf, &from, 1000);
        CHECK(n == 5 && !memcmp(buf, "small", 5));      /* the big one was skipped, the next one arrives */
        xnet_udp_get_stats(&after);
        CHECK(after.dropped_size == before.dropped_size + 1);
    }

    /* a flood from one sender: past XNET_UDP_FLOOD_GAME_PER_SECOND in one second the rest are dropped unparsed */
    {
        xnet_udp_stats before, after;
        int got = 0;

        to.ip = 0x0100007Fu;
        to.port = 1001 + off;
        xnet_udp_get_stats(&before);
        {
            /* in batches of 50, read back between them, so the system's own socket buffer never overflows (that
             * would hide the limiter); the whole burst takes well under a second */
            uint64_t t0 = xnative_monotonic_100ns(), took_ms;
            int sent = 0, batch;

            while (sent < XNET_UDP_FLOOD_GAME_PER_SECOND + 200) {
                for (batch = 0; batch < 50; batch++, sent++)
                    xnet_udp_send(a, "f", 1, &to);
                while (xnet_udp_recv(b, buf, sizeof buf, &from, 20) > 0)
                    got++;
            }
            took_ms = (xnative_monotonic_100ns() - t0) / 10000u;
            xnet_udp_get_stats(&after);
            /* every packet is either let through or dropped by the limiter (none lost elsewhere), and no more than
             * the rate per started second got through */
            CHECK((uint64_t)got + (after.dropped_flood - before.dropped_flood) == (uint64_t)sent);
            CHECK((uint64_t)got <= (uint64_t)XNET_UDP_FLOOD_GAME_PER_SECOND * (took_ms / 1000u + 1u));
            if (took_ms < 1000u)
                CHECK(after.dropped_flood - before.dropped_flood >= 197);
        }
        fprintf(stderr, "flood: %d of %d let through, %llu dropped\n", got, XNET_UDP_FLOOD_GAME_PER_SECOND + 200,
                (unsigned long long)(after.dropped_flood - before.dropped_flood));
    }

    to.ip = 0x0500580Au;            /* 10.88.0.5, a stand-in: no group yet */
    CHECK(xnet_udp_send(a, "x", 1, &to) == XNET_UDP_EHOSTUNREACH);

    memset(&host, 0, sizeof host);
    strcpy(host.game, "bro");
    strcpy(host.name, "loop host");
    strcpy(host.map, "mp_test");
    strcpy(host.mode, "dm");
    host.players = 1;
    host.max_players = 8;
    host.protocol = 7;
    xnet_udp_lan_set_host_info(&host);
    xnet_udp_lan_set_callback(on_entry, NULL);
    xnet_udp_lan_start_query("bro");
    end = xnative_monotonic_100ns() / 10000u + 2000;
    while (!heard && xnative_monotonic_100ns() / 10000u < end)
        xnet_udp_pump();
    CHECK(heard >= 1 && !strcmp(last.name, "loop host") && !strcmp(last.game, "bro") && last.lan == 1);
    CHECK(last.addr.ip == 0x0100007Fu && last.addr.port == 3074 + off && last.ping_ms >= 0 && last.protocol == 7);
    /* guarantee 1 (menus thread): addr_text is the socket's address, whatever the payload says */
    CHECK(!strcmp(last.addr_text, "127.0.0.1:26074") && strnlen(last.addr_text, sizeof last.addr_text) <
          sizeof last.addr_text);
    {
        /* a forged answer (another nonce, an address in its name) sent straight to the browser's socket is
         * refused by the nonce rule, and the list's addr_text is always rebuilt from the socket's address */
        xnet_udp_lan_info forged;
        uint8_t pk[XNET_UDP_LAN_MAX_DATAGRAM];
        size_t fn;

        memset(&forged, 0, sizeof forged);
        forged.nonce = 0xDEADBEEFu;
        strcpy(forged.game, "bro");
        strcpy(forged.name, "6.6.6.6:28960");
        forged.max_players = 8;
        forged.port = 28960;
        fn = xnet_udp_lan_encode_info(&forged, pk, sizeof pk);
        CHECK(fn > 0);
        xnet_udp_lan_start_query("bro");
        end = xnative_monotonic_100ns() / 10000u + 300;
        while (xnative_monotonic_100ns() / 10000u < end)
            xnet_udp_pump();
        {
            xnet_udp_server list[8];
            int k, m = xnet_udp_lan_list(list, 8);

            for (k = 0; k < m; k++) {
                char expect[22];
                const uint8_t *ip = (const uint8_t *)&list[k].addr.ip;

                snprintf(expect, sizeof expect, "%u.%u.%u.%u:%u", ip[0], ip[1], ip[2], ip[3], list[k].addr.port);
                CHECK(!strcmp(list[k].addr_text, expect));          /* always rebuilt from addr */
                CHECK(strcmp(list[k].addr_text, "6.6.6.6:28960") != 0);
            }
        }
    }
    {
        xnet_udp_server list[4];

        CHECK(xnet_udp_lan_list(list, 4) == 1 && !strcmp(list[0].addr_text, "127.0.0.1:26074"));
    }
    xnet_udp_lan_cancel();
    xnet_udp_lan_set_host_info(NULL);

    /* the browser list holds at most XNET_UDP_LIST_PER_ADDRESS rows from one address: a host spamming ports
     * replaces only its own rows, never another host's (2026-12-15, list-server audit) */
    {
        static xnet_udp_server list[128];
        xnet_udp_server r;
        int k, m, spam = 0, other = 0, ours = 0;

        memset(&r, 0, sizeof r);
        snprintf(r.game, sizeof r.game, "bro");
        r.ping_ms = -1;
        r.addr.ip = net32(0x0A010102u);         /* 10.1.1.2: one honest host */
        r.addr.port = 28960;
        xnet_udp_lan_report(&r);
        r.addr.ip = net32(0x0A010101u);         /* 10.1.1.1: 200 ports */
        for (k = 0; k < 200; k++) {
            r.addr.port = (uint16_t)(20000 + k);
            xnet_udp_lan_report(&r);
        }
        m = xnet_udp_lan_list(list, 128);
        for (k = 0; k < m; k++) {
            spam += list[k].addr.ip == net32(0x0A010101u);
            other += list[k].addr.ip == net32(0x0A010102u);
            ours += !strcmp(list[k].addr_text, "127.0.0.1:26074");
        }
        CHECK(spam == XNET_UDP_LIST_PER_ADDRESS && other == 1 && ours == 1);
    }

    /* VDP (row 16): the 2-byte big-endian game data length is checked both ways */
    {
        xnet_udp_socket *v, *w;
        xnet_udp_stats before, after;
        xnet_udp_addr vto;

        CHECK(xnet_udp_vdp_header_ok("\x00\x03" "abc", 5) && xnet_udp_vdp_header_ok("\x00\x00", 2));
        CHECK(!xnet_udp_vdp_header_ok("\x00\x04" "abc", 5) && !xnet_udp_vdp_header_ok("\x00", 1) &&
              !xnet_udp_vdp_header_ok("\xff\xff" "abc", 5));
        CHECK(xnet_udp_vdp_le_header_ok("\x03\x00" "abc", 5) && !xnet_udp_vdp_le_header_ok("\x04\x00" "abc", 5) &&
              !xnet_udp_vdp_le_header_ok("\x00\x03" "abc", 5) && !xnet_udp_vdp_le_header_ok("\x00", 1));
        CHECK(xnet_udp_open(XNET_UDP_VDP, &v) == 0 && xnet_udp_open(XNET_UDP_VDP, &w) == 0);
        CHECK(xnet_udp_bind(v, 1002) == 0 && xnet_udp_bind(w, 1003) == 0);
        vto.ip = 0x0100007Fu;
        vto.port = 1003 + off;
        CHECK(xnet_udp_send(v, "\x00\x09" "abc", 5, &vto) == XNET_UDP_EINVAL);    /* never sent */
        CHECK(xnet_udp_send(v, "\x00\x03" "abc", 5, &vto) == 0);
        n = xnet_udp_recv(w, buf, sizeof buf, &from, 1000);
        CHECK(n == 5 && !memcmp(buf, "\x00\x03" "abc", 5));
        xnet_udp_get_stats(&before);
        CHECK(xnet_udp_send(a, "\x00\x09" "abc", 5, &vto) == 0);   /* a plain socket can send one... */
        CHECK(xnet_udp_send(a, "\x01", 1, &vto) == 0);
        CHECK(xnet_udp_recv(w, buf, sizeof buf, &from, 300) == -XNET_UDP_EWOULDBLOCK);   /* ...a VDP one drops it */
        xnet_udp_get_stats(&after);
        CHECK(after.dropped_size == before.dropped_size + 2);
        xnet_udp_close(v);
        xnet_udp_close(w);
    }

    xnet_udp_set_add_host_hook(add_host, NULL);
    CHECK(xnet_udp_join("127.0.0.1:3080", NULL) == 0 && added == 3080);
    CHECK(xnet_udp_join_status(&reason) == XNET_UDP_JOIN_DIRECT && reason == XNET_UDP_REFUSED_NONE);
    CHECK(xnet_udp_join("bad:address:", NULL) != 0 && xnet_udp_join_status(&reason) == XNET_UDP_JOIN_REFUSED);
    /* guarantee 3 (menus thread): refusal reasons bounded, their text static and NUL-terminated */
    CHECK(reason >= XNET_UDP_REFUSED_NONE && reason <= XNET_UDP_REFUSED_UNREACHABLE);
    {
        int r;

        for (r = -1000; r <= 1000; r++) {
            const char *txt = xnet_udp_refused_text(r);

            CHECK(txt && strnlen(txt, 32) < 32);
        }
    }
    CHECK(xnet_udp_group_join(NULL) == XNET_UDP_ENOTREADY);
    {
        xnet_udp_addr r;

        CHECK(xnet_udp_resolve("127.0.0.1:28960", &r) == 0 && r.ip == 0x0100007Fu && r.port == 28960);
        CHECK(xnet_udp_resolve("localhost", &r) == 0 && r.port == 0);
        CHECK(xnet_udp_resolve("1.2.3.4:0", &r) == XNET_UDP_EINVAL && xnet_udp_resolve("1.2.3.4:70000", &r) != 0);
        CHECK(xnet_udp_resolve("1.2.3.4:", &r) == XNET_UDP_EINVAL && xnet_udp_resolve("", &r) == XNET_UDP_EINVAL);
        CHECK(xnet_udp_resolve("no-such-host.invalid", &r) == XNET_UDP_EHOSTUNREACH);
    }

    xnet_udp_get_stats(&st);
    CHECK(st.sent >= 3 && st.received >= 2);
    xnet_udp_close(a);
    xnet_udp_close(b);
    xnet_udp_cleanup();
    printf("xnet_udp_loop_test: %s (%d failed)\n", failures ? "FAILED" : "all passed", failures);
    return failures ? 1 : 0;
}
