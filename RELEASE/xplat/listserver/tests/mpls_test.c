/* mpls_test.c: MPLS unit and scenario tests, no sockets: every node talks through an in-memory network with a fake
 * clock, so the whole protocol (handshake, list, pages, status, ping, expiry, replay, spoofing, rate limits, relay,
 * punching, hostile servers, frame-rate independence) is checked the same on Linux and under Wine.
 * Exit 0 = all passed. [mp-listserver] 2026-12-14. Project code, MIT. */
#include "mpls/mpls.h"

#include <sodium.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_fail, g_checks;
#define CHECK(cond)                                                                    \
    do {                                                                               \
        g_checks++;                                                                    \
        if (!(cond)) {                                                                 \
            g_fail++;                                                                  \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);            \
        }                                                                              \
    } while (0)

/* ---------------------------------------------------------------------------------------------------------------
 * the in-memory network
 * ------------------------------------------------------------------------------------------------------------- */
#define MAX_EP 2400
#define QCAP 131072
typedef struct endpoint {
    mpls_addr addr;
    mpls_node *node;
    int punched, relay_open, relay_rx;
    uint32_t channel;
    uint8_t pinned[32];
    int pinned_set;
} endpoint;
typedef struct pkt {
    mpls_addr from, to;
    uint16_t len;
    uint8_t data[MPLS_MAX_DATAGRAM + 1];
} pkt;

static endpoint g_ep[MAX_EP];
static int g_nep;
static pkt *g_q;
static int g_qhead, g_qtail;
static uint64_t g_now;
static int g_drop_all_to_port;   /* port whose incoming traffic is lost (a NAT that drops strangers) */
static int (*g_tap)(pkt *p);     /* return 0 to drop */
static size_t g_max_unauth_answer_ratio_violations;

static int pkt_type(const uint8_t *d, size_t n)
{
    return n >= 8 && !memcmp(d, "MPLS", 4) ? d[5] : -1;
}

static void net_send(void *user, const mpls_addr *to, const uint8_t *data, size_t size)
{
    endpoint *ep = (endpoint *)user;
    pkt *p;
    if (((g_qtail + 1) % QCAP) == g_qhead)
        return;   /* the network is full: loss */
    p = &g_q[g_qtail];
    g_qtail = (g_qtail + 1) % QCAP;
    p->from = ep->addr;
    p->to = *to;
    p->len = (uint16_t)size;
    memcpy(p->data, data, size);
    if (getenv("MPLS_TEST_TRACE"))
        fprintf(stderr, "t=%llu %u.%u.%u.%u:%u -> port %u type %d len %u\n", (unsigned long long)g_now, ep->addr.ip[0],
                ep->addr.ip[1], ep->addr.ip[2], ep->addr.ip[3], ep->addr.port, to->port, pkt_type(data, size),
                (unsigned)size);
    /* nothing unauthenticated may be answered with more bytes than a HELLO (96) */
    if ((pkt_type(data, size) == MPLS_PKT_CHALLENGE || pkt_type(data, size) == MPLS_PKT_VERSION) && size > 96)
        g_max_unauth_answer_ratio_violations++;
}

static void cb_punched(void *user, const mpls_addr *peer, const uint8_t pk[32])
{
    (void)peer, (void)pk;
    ((endpoint *)user)->punched++;
}
static void cb_relay_open(void *user, uint32_t ch, const uint8_t pk[32])
{
    endpoint *e = (endpoint *)user;
    (void)pk;
    e->relay_open++;
    e->channel = ch;
}
static void cb_relay_data(void *user, uint32_t ch, const uint8_t *d, size_t n)
{
    (void)ch, (void)d, (void)n;
    ((endpoint *)user)->relay_rx++;
}
static void cb_key(void *user, const mpls_addr *a, const uint8_t pk[32])
{
    endpoint *e = (endpoint *)user;
    (void)a;
    memcpy(e->pinned, pk, 32);
    e->pinned_set = 1;
}

static void net_reset(void)
{
    int i;
    for (i = 0; i < g_nep; i++)
        mpls_node_destroy(g_ep[i].node);
    memset(g_ep, 0, sizeof g_ep);
    g_nep = 0;
    g_qhead = g_qtail = 0;
    g_now = 1000000;
    g_drop_all_to_port = 0;
    g_tap = NULL;
}

static mpls_addr ip4(int a, int b, int c, int d, int port)
{
    mpls_addr x;
    memset(&x, 0, sizeof x);
    x.family = 4;
    x.ip[0] = (uint8_t)a, x.ip[1] = (uint8_t)b, x.ip[2] = (uint8_t)c, x.ip[3] = (uint8_t)d;
    x.port = (uint16_t)port;
    return x;
}

static mpls_keypair g_server_key;

static endpoint *add_server(mpls_addr addr, int relay, const mpls_limits *lim)
{
    endpoint *e = &g_ep[g_nep++];
    mpls_node_config c;
    memset(&c, 0, sizeof c);
    c.roles = MPLS_ROLE_MASTER | (relay ? MPLS_ROLE_RELAY : 0);
    if (lim)
        c.limits = *lim;
    else
        mpls_limits_server_default(&c.limits);
    c.identity = g_server_key;
    c.callbacks.user = e;
    c.callbacks.send = net_send;
    e->addr = addr;
    e->node = mpls_node_create(&c, g_now);
    return e;
}

static endpoint *add_client_ex(mpls_addr addr, mpls_addr server, const uint8_t *server_pk, int max_sessions,
                               uint8_t game, const mpls_keypair *identity)
{
    endpoint *e = &g_ep[g_nep++];
    mpls_node_config c;
    memset(&c, 0, sizeof c);
    c.roles = MPLS_ROLE_CLIENT;
    c.game = game;
    mpls_limits_client_default(&c.limits);
    if (max_sessions)
        c.limits.max_sessions = max_sessions;
    if (identity)
        c.identity = *identity;
    else
        mpls_keypair_generate(&c.identity);
    c.server = server;
    if (server_pk) {
        memcpy(c.server_pk, server_pk, 32);
        c.server_pk_known = 1;
    }
    c.callbacks.user = e;
    c.callbacks.send = net_send;
    c.callbacks.on_punched = cb_punched;
    c.callbacks.on_relay_open = cb_relay_open;
    c.callbacks.on_relay_data = cb_relay_data;
    c.callbacks.on_server_key = cb_key;
    e->addr = addr;
    e->node = mpls_node_create(&c, g_now);
    return e;
}

static endpoint *add_client(mpls_addr addr, mpls_addr server, const uint8_t *server_pk, int max_sessions)
{
    return add_client_ex(addr, server, server_pk, max_sessions, MPLS_GAME_COD3, NULL);
}

static endpoint *find_ep(const mpls_addr *a)
{
    int i;
    for (i = 0; i < g_nep; i++)
        if (mpls_addr_equal(&g_ep[i].addr, a))
            return &g_ep[i];
    return NULL;
}

static void deliver(void)
{
    int guard = 0;
    while (g_qhead != g_qtail && guard++ < QCAP * 4) {
        pkt *p = &g_q[g_qhead];
        endpoint *e;
        g_qhead = (g_qhead + 1) % QCAP;
        if (g_drop_all_to_port && p->to.port == g_drop_all_to_port)
            continue;
        if (g_tap && !g_tap(p))
            continue;
        e = find_ep(&p->to);
        if (e)
            mpls_node_input(e->node, &p->from, p->data, p->len, g_now);
    }
}

/* advance the fake clock by `total` ms in steps of `step` ms (the "frame rate") */
static void run(uint64_t total, uint64_t step)
{
    uint64_t end = g_now + total;
    while (g_now < end) {
        int i;
        g_now += step;
        deliver();
        for (i = 0; i < g_nep; i++)
            mpls_node_update(g_ep[i].node, g_now);
        deliver();
    }
}

static mpls_server_info make_info(const char *name, int players)
{
    mpls_server_info i;
    memset(&i, 0, sizeof i);
    i.game_port = 3074;
    i.protocol = 7;
    i.players = (uint8_t)players;
    i.max_players = 16;
    snprintf(i.name, sizeof i.name, "%s", name);
    snprintf(i.map, sizeof i.map, "mp_toujane");
    snprintf(i.mode, sizeof i.mode, "tdm");
    snprintf(i.build, sizeof i.build, "test-1");
    return i;
}

static int browse_until_done(endpoint *b, uint64_t limit_ms, uint64_t step)
{
    uint64_t end = g_now + limit_ms;
    int st = MPLS_BROWSER_IDLE;
    while (g_now < end) {
        run(step, step);
        st = mpls_node_browser_state(b->node, NULL, NULL);
        if (st == MPLS_BROWSER_DONE || st == MPLS_BROWSER_FAILED)
            break;
    }
    return st;
}

static mpls_browser_entry g_rows[MPLS_MAX_BROWSER];

/* ---------------------------------------------------------------------------------------------------------------
 * codec tests
 * ------------------------------------------------------------------------------------------------------------- */
static void every_prefix_refused(const uint8_t *buf, size_t len)
{
    size_t k;
    mpls_msg m;
    uint8_t longer[MPLS_MAX_INNER + 2];
    for (k = 0; k < len; k++)
        CHECK(!mpls_msg_decode(buf, k, &m));
    if (len < sizeof longer) {   /* one byte too many is refused too */
        memcpy(longer, buf, len);
        longer[len] = 0;
        CHECK(!mpls_msg_decode(longer, len + 1, &m));
    }
}

static void test_codec(void)
{
    static mpls_msg m, d;
    uint8_t buf[MPLS_MAX_INNER];
    size_t len;
    int i;

    /* heartbeat round trip */
    memset(&m, 0, sizeof m);
    m.type = MPLS_MSG_HEARTBEAT;
    m.u.heartbeat.info = make_info("Bob's server", 3);
    len = mpls_msg_encode(&m, buf, sizeof buf);
    CHECK(len > 0);
    CHECK(mpls_msg_decode(buf, len, &d) && d.type == MPLS_MSG_HEARTBEAT);
    CHECK(!strcmp(d.u.heartbeat.info.name, "Bob's server") && d.u.heartbeat.info.players == 3);
    CHECK(d.u.heartbeat.info.protocol == 7 && d.u.heartbeat.info.game_port == 3074);
    every_prefix_refused(buf, len);

    /* a full SERVERS page with IPv6 and long text: as many as fit, and the count says so */
    memset(&m, 0, sizeof m);
    m.type = MPLS_MSG_SERVERS;
    m.u.servers.request_id = 42;
    m.u.servers.count = MPLS_SERVERS_MAX_ITEMS;
    for (i = 0; i < MPLS_SERVERS_MAX_ITEMS; i++) {
        mpls_list_item *it = &m.u.servers.item[i];
        char name[80];
        memset(name, 'x', 64);
        name[64] = 0;
        it->addr.family = 6;
        it->addr.ip[0] = 0x20, it->addr.ip[15] = (uint8_t)i;
        it->addr.port = 3074;
        it->pk[0] = (uint8_t)i;
        it->info = make_info(name, 1);
        memcpy(it->info.map, name, 65);
        memcpy(it->info.mode, name, 65);
    }
    len = mpls_msg_encode(&m, buf, sizeof buf);
    CHECK(len > 0 && len <= MPLS_MAX_INNER);
    CHECK(mpls_msg_decode(buf, len, &d) && d.u.servers.count > 0 && d.u.servers.count < MPLS_SERVERS_MAX_ITEMS);
    CHECK(d.u.servers.item[0].addr.family == 6 && d.u.servers.item[0].addr.port == 3074);
    every_prefix_refused(buf, len);

    /* every other message type round-trips and refuses every prefix */
    {
        static const uint8_t types[] = {MPLS_MSG_HEARTBEAT_ACK, MPLS_MSG_GETSERVERS, MPLS_MSG_GETSTATUS,
                                        MPLS_MSG_STATUS, MPLS_MSG_PUNCH_REQUEST, MPLS_MSG_INTRODUCE,
                                        MPLS_MSG_RELAY_OPEN, MPLS_MSG_RELAY_OPENED, MPLS_MSG_RELAY_DATA,
                                        MPLS_MSG_RELAY_CLOSE, MPLS_MSG_ERROR};
        static const uint8_t payload[100] = {1, 2, 3};
        size_t t;
        for (t = 0; t < sizeof types; t++) {
            memset(&m, 0, sizeof m);
            m.type = types[t];
            m.u.introduce.peer = ip4(8, 8, 8, 8, 1);   /* only read by INTRODUCE */
            if (m.type == MPLS_MSG_STATUS) {
                m.u.status.info = make_info("s", 1);
                m.u.status.player_count = 2;
                snprintf(m.u.status.player[0].name, 33, "alice");
                snprintf(m.u.status.player[1].name, 33, "bob");
                m.u.status.player[1].score = -5;
            }
            if (m.type == MPLS_MSG_RELAY_DATA) {
                m.u.relay_data.channel = 9;
                m.u.relay_data.data = payload;
                m.u.relay_data.size = sizeof payload;
            }
            if (m.type == MPLS_MSG_GETSERVERS) {
                m.u.getservers.has_cursor = 1;
                m.u.getservers.game = MPLS_GAME_FH;
            }
            len = mpls_msg_encode(&m, buf, sizeof buf);
            CHECK(len > 0);
            CHECK(mpls_msg_decode(buf, len, &d) && d.type == types[t]);
            if (m.type == MPLS_MSG_STATUS)
                CHECK(d.u.status.player_count == 2 && d.u.status.player[1].score == -5 &&
                      !strcmp(d.u.status.player[0].name, "alice"));
            if (m.type == MPLS_MSG_RELAY_DATA)
                CHECK(d.u.relay_data.size == sizeof payload && !memcmp(d.u.relay_data.data, payload, 100));
            every_prefix_refused(buf, len);
        }
    }

    /* hostile text on the wire is refused whole, not cut and kept */
    {
        static const char *bad[] = {"a\x01" "b", "\x1b[2J", "\xc3\x28", "\xed\xa0\x80", "x\xe2\x80\xae" "evil",
                                    "\xef\xbb\xbf" "bom", "\xc0\xaf", "\xf4\x90\x80\x80"};
        size_t k;
        for (k = 0; k < sizeof bad / sizeof bad[0]; k++) {
            uint8_t raw[64];
            size_t n = 0, bl = strlen(bad[k]);
            raw[n++] = MPLS_MSG_HEARTBEAT;
            raw[n++] = 0x0C, raw[n++] = 0x02;               /* game port */
            raw[n++] = 0, raw[n++] = 0, raw[n++] = 0, raw[n++] = 1;   /* protocol */
            raw[n++] = 1, raw[n++] = 2, raw[n++] = 0;       /* players, max, flags */
            raw[n++] = (uint8_t)bl;
            memcpy(raw + n, bad[k], bl);
            n += bl;
            raw[n++] = 0, raw[n++] = 0, raw[n++] = 0;       /* map, mode, build empty */
            CHECK(!mpls_msg_decode(raw, n, &d));
            /* the same with clean text is accepted (the layout above is right) */
            raw[10] = 1;
            raw[11] = 'a';
            memmove(raw + 12, raw + 11 + bl, 3);
            CHECK(mpls_msg_decode(raw, 15, &d));
        }
    }
    /* counts and lengths from the wire are never trusted */
    {
        uint8_t raw[32] = {MPLS_MSG_SERVERS, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 200};
        CHECK(!mpls_msg_decode(raw, 19, &d));   /* 200 items claimed */
        raw[18] = 1;
        CHECK(!mpls_msg_decode(raw, 19, &d));   /* 1 item claimed, none there */
        {
            uint8_t rd[8] = {MPLS_MSG_RELAY_DATA, 0, 0, 0, 1, 0xFF, 0xFF, 1};
            CHECK(!mpls_msg_decode(rd, 8, &d));   /* 65535 bytes claimed */
        }
        CHECK(!mpls_msg_decode(buf, MPLS_MAX_INNER + 1, &d));
        CHECK(!mpls_msg_decode(NULL, 5, &d));
    }
    /* the cleaner */
    {
        char out[70];
        CHECK(mpls_clean_text("ab\x01" "c", 4, out, sizeof out, 64) == 3 && !strcmp(out, "abc"));
        CHECK(mpls_clean_text("\xc3\xa9\xc3\xa9", 4, out, sizeof out, 3) == 2);   /* cut between characters */
        CHECK(mpls_clean_text("x\xe2\x80\x8by", 5, out, sizeof out, 64) == 2);     /* zero-width space gone */
    }
}

static void test_addresses(void)
{
    mpls_addr a;
    char t[80];
    uint8_t pk[32], pk2[32];
    int known;
    CHECK(mpls_addr_parse("1.2.3.4:5", 9, &a) == 0 && a.family == 4 && a.port == 5 && a.ip[3] == 4);
    CHECK(mpls_addr_parse("1.2.3.4", 9, &a) == 0 && a.port == 9);
    CHECK(mpls_addr_parse("[2001:db8::1]:80", 9, &a) == 0 && a.family == 6 && a.ip[15] == 1 && a.port == 80);
    mpls_addr_format(&a, t, sizeof t);
    CHECK(!strcmp(t, "[2001:db8::1]:80"));
    CHECK(mpls_addr_parse("::1", 7, &a) == 0 && a.ip[15] == 1);
    mpls_addr_format(&a, t, sizeof t);
    CHECK(!strcmp(t, "[::1]:7"));
    CHECK(mpls_addr_parse("[::ffff:1.2.3.4]:1", 9, &a) == 0 && a.ip[10] == 0xFF && a.ip[15] == 4);
    CHECK(mpls_addr_parse("[1:0:0:2:0:0:0:3]:1", 9, &a) == 0);
    mpls_addr_format(&a, t, sizeof t);
    CHECK(!strcmp(t, "[1:0:0:2::3]:1"));
    {
        static const char *bad[] = {"", "1.2.3", "1.2.3.4.5", "256.1.1.1", "1.2.3.4:0", "1.2.3.4:65536",
                                    "1.2.3.4:", "[::1", "[::1]x", ":::", "1::2::3", "12345::", "a.b.c.d",
                                    "1.2.3.4:5x", "[1:2:3:4:5:6:7:8:9]:1", "01234.1.1.1", "1:2"};
        size_t k;
        for (k = 0; k < sizeof bad / sizeof bad[0]; k++)
            CHECK(mpls_addr_parse(bad[k], 9, &a) != 0);
    }
    CHECK(mpls_server_setting_parse("10.0.0.1", &a, pk, &known) == 0 && !known && a.port == MPLS_DEFAULT_PORT);
    memset(pk, 0xAB, 32);
    mpls_key_to_text(pk, t, sizeof t);
    {
        char setting[128];
        snprintf(setting, sizeof setting, "10.0.0.1:99#%s", t);
        CHECK(mpls_server_setting_parse(setting, &a, pk2, &known) == 0 && known && !memcmp(pk, pk2, 32));
        setting[strlen(setting) - 1] = 'z';
        CHECK(mpls_server_setting_parse(setting, &a, pk2, &known) != 0);
    }
    CHECK(mpls_game_from_name("bro") == MPLS_GAME_BRO && !strcmp(mpls_game_name(MPLS_GAME_COD3), "cod3mp"));
}

/* ---------------------------------------------------------------------------------------------------------------
 * scenario tests
 * ------------------------------------------------------------------------------------------------------------- */
static void test_list_and_status(uint64_t step)
{
    endpoint *srv, *host, *b;
    mpls_addr sa = ip4(44, 1, 1, 1, 27950);
    uint32_t gen0, gen1;
    int n, st;
    mpls_stats ss;
    mpls_player pl[2];

    net_reset();
    srv = add_server(sa, 1, NULL);
    host = add_client(ip4(44, 2, 2, 2, 5000), sa, g_server_key.pk, 0);
    b = add_client(ip4(44, 3, 3, 3, 6000), sa, g_server_key.pk, 0);
    memset(pl, 0, sizeof pl);
    snprintf(pl[0].name, 33, "host");
    snprintf(pl[1].name, 33, "guest");
    {
        mpls_server_info info = make_info("Test host", 2);
        CHECK(mpls_node_host(host->node, &info, pl, 2, 1) == 0);
    }
    run(2000, step);
    mpls_node_stats(srv->node, &ss);
    CHECK(ss.listings == 1);
    mpls_node_browser_state(b->node, &gen0, NULL);
    CHECK(mpls_node_browser_refresh(b->node, MPLS_GAME_COD3, 0, 0) == 0);
    st = browse_until_done(b, 10000, step);
    CHECK(st == MPLS_BROWSER_DONE);
    mpls_node_browser_state(b->node, &gen1, NULL);
    CHECK(gen1 > gen0);
    n = mpls_node_browser_list(b->node, g_rows, MPLS_MAX_BROWSER);
    CHECK(n == 1);
    if (n == 1) {
        CHECK(!strcmp(g_rows[0].info.name, "Test host"));
        CHECK(g_rows[0].has_status && g_rows[0].player_count == 2 && !strcmp(g_rows[0].players[1].name, "guest"));
        CHECK(g_rows[0].ping_ms >= 0 && g_rows[0].ping_ms <= (int)(2 * step + 1));
        CHECK(!strcmp(g_rows[0].addr_text, "44.2.2.2:5000"));
        CHECK(g_rows[0].game == MPLS_GAME_COD3);
    }
    /* another game's browser sees nothing */
    CHECK(mpls_node_browser_refresh(b->node, MPLS_GAME_BRO, 0, 0) == 0);
    CHECK(browse_until_done(b, 10000, step) == MPLS_BROWSER_DONE);
    CHECK(mpls_node_browser_list(b->node, g_rows, MPLS_MAX_BROWSER) == 0);
    /* filter: hide full / protocol */
    CHECK(mpls_node_browser_refresh(b->node, MPLS_GAME_COD3, 99, 0) == 0);
    CHECK(browse_until_done(b, 10000, step) == MPLS_BROWSER_DONE);
    CHECK(mpls_node_browser_list(b->node, g_rows, MPLS_MAX_BROWSER) == 0);

    /* the host stops: its listing goes when it says so */
    mpls_node_host(host->node, NULL, NULL, 0, 0);
    run(2000, step);
    mpls_node_stats(srv->node, &ss);
    CHECK(ss.listings == 0);
    /* and a host that just vanishes expires after listing_expiry_ms (45 s) */
    {
        mpls_server_info info = make_info("Gone soon", 1);
        mpls_node_host(host->node, &info, NULL, 0, 1);
        run(2000, step);
        mpls_node_stats(srv->node, &ss);
        CHECK(ss.listings == 1);
        g_drop_all_to_port = 27950;   /* the host's heartbeats stop reaching the server */
        run(40000, step);
        mpls_node_stats(srv->node, &ss);
        CHECK(ss.listings == 1);
        run(8000, step);
        mpls_node_stats(srv->node, &ss);
        CHECK(ss.listings == 0);
    }
    CHECK(g_max_unauth_answer_ratio_violations == 0);
}

/* Frame-rate independence: the same 120 s with updates every 5, 16, 33, 50 and 250 ms: the same heartbeats. */
static int g_hb_count;
static int tap_count_heartbeats(pkt *p)
{
    if (p->to.port == 27950 && pkt_type(p->data, p->len) == MPLS_PKT_SEALED && p->len > 60)
        g_hb_count++;
    return 1;
}
static void test_frame_rate(void)
{
    static const uint64_t steps[] = {5, 16, 33, 50, 250};
    int counts[5], k;
    for (k = 0; k < 5; k++) {
        endpoint *host;
        mpls_addr sa = ip4(44, 1, 1, 1, 27950);
        mpls_server_info info = make_info("fps", 1);
        net_reset();
        add_server(sa, 0, NULL);
        host = add_client(ip4(44, 2, 2, 2, 5000), sa, g_server_key.pk, 0);
        mpls_node_host(host->node, &info, NULL, 0, 1);
        g_hb_count = 0;
        g_tap = tap_count_heartbeats;
        run(120000, steps[k]);
        counts[k] = g_hb_count;
    }
    for (k = 1; k < 5; k++)
        CHECK(counts[k] >= counts[0] - 1 && counts[k] <= counts[0] + 1);
    CHECK(counts[0] >= 8 && counts[0] <= 10);   /* one at once, then every 15 s: 9 in 120 s */
    printf("frame-rate: heartbeats in 120 s at 5/16/33/50/250 ms steps: %d %d %d %d %d\n", counts[0], counts[1],
           counts[2], counts[3], counts[4]);
}

/* Pages: 100 hosts arrive whole; 2100 hosts stop at the browser's 2048 rows. */
static void test_pages(int hosts, int expect_rows)
{
    endpoint *b;
    mpls_addr sa = ip4(44, 1, 1, 1, 27950);
    int i, n;
    mpls_limits lim;
    net_reset();
    mpls_limits_server_default(&lim);
    add_server(sa, 0, &lim);
    for (i = 0; i < hosts; i++) {
        char name[32];
        endpoint *h = add_client(ip4(45, 1 + i / 250, i % 250, 1, 4000), sa, g_server_key.pk, 4);
        mpls_server_info info;
        snprintf(name, sizeof name, "host %d", i);
        info = make_info(name, i % 16);
        mpls_node_host(h->node, &info, NULL, 0, 1);
    }
    b = add_client(ip4(44, 3, 3, 3, 6000), sa, g_server_key.pk, 0);
    run(3000, 50);
    CHECK(mpls_node_browser_refresh(b->node, MPLS_GAME_COD3, 0, 0) == 0);
    {
        const char *reason = "";
        int st = browse_until_done(b, 120000, 50);
        mpls_node_browser_state(b->node, NULL, &reason);
        CHECK(st == MPLS_BROWSER_DONE);
        if (st != MPLS_BROWSER_DONE)
            printf("pages: state %d reason \"%s\"\n", st, reason);
    }
    n = mpls_node_browser_list(b->node, g_rows, MPLS_MAX_BROWSER);
    CHECK(n == expect_rows);
    printf("pages: %d hosts -> %d rows\n", hosts, n);
    /* filtering on the server: hide empty drops the hosts with 0 players (every 16th) */
    if (hosts == 100) {
        int with_status = 0;
        for (i = 0; i < n; i++)
            with_status += g_rows[i].has_status;
        CHECK(with_status == n);
        CHECK(mpls_node_browser_refresh(b->node, MPLS_GAME_COD3, 0, MPLS_FILTER_HIDE_EMPTY) == 0);
        CHECK(browse_until_done(b, 60000, 50) == MPLS_BROWSER_DONE);
        CHECK(mpls_node_browser_list(b->node, g_rows, MPLS_MAX_BROWSER) == 100 - 7);
    }
}

/* A pinned key that doesn't match: the browser fails with "key changed"; trust on first use pins it. */
static void test_keys(void)
{
    endpoint *b, *b2;
    mpls_addr sa = ip4(44, 1, 1, 1, 27950);
    uint8_t wrong[32];
    const char *reason = NULL;
    net_reset();
    add_server(sa, 0, NULL);
    memset(wrong, 7, 32);
    b = add_client(ip4(44, 3, 3, 3, 6000), sa, wrong, 0);
    mpls_node_browser_refresh(b->node, MPLS_GAME_COD3, 0, 0);
    CHECK(browse_until_done(b, 10000, 20) == MPLS_BROWSER_FAILED);
    mpls_node_browser_state(b->node, NULL, &reason);
    CHECK(reason && !strcmp(reason, mpls_strerror(MPLS_EKEY)));
    b2 = add_client(ip4(44, 3, 3, 4, 6000), sa, NULL, 0);
    mpls_node_browser_refresh(b2->node, MPLS_GAME_COD3, 0, 0);
    CHECK(browse_until_done(b2, 10000, 20) == MPLS_BROWSER_DONE);
    CHECK(b2->pinned_set && !memcmp(b2->pinned, g_server_key.pk, 32));
}

/* Replays, spoofed sources, broken handshakes and floods are dropped and counted, never answered big. */
static pkt g_captured;
static int g_capture_sealed;
static int tap_capture(pkt *p)
{
    if (g_capture_sealed && p->to.port == 27950 && pkt_type(p->data, p->len) == MPLS_PKT_SEALED) {
        g_captured = *p;
        g_capture_sealed = 0;
    }
    return 1;
}
static void test_attacks(void)
{
    endpoint *srv, *host;
    mpls_addr sa = ip4(44, 1, 1, 1, 27950), evil = ip4(66, 6, 6, 6, 666);
    mpls_stats before, after;
    uint8_t hello[96];
    int i, answers;
    mpls_server_info info = make_info("victim", 1);

    net_reset();
    srv = add_server(sa, 1, NULL);
    host = add_client(ip4(44, 2, 2, 2, 5000), sa, g_server_key.pk, 0);
    g_tap = tap_capture;
    g_capture_sealed = 1;
    mpls_node_host(host->node, &info, NULL, 0, 1);
    run(2000, 20);
    CHECK(g_captured.len > 0);

    /* replay the captured sealed packet: dropped as a replay */
    mpls_node_stats(srv->node, &before);
    mpls_node_input(srv->node, &g_captured.from, g_captured.data, g_captured.len, g_now);
    mpls_node_stats(srv->node, &after);
    CHECK(after.dropped_replay == before.dropped_replay + 1);
    /* the same bytes from another address: refused (sessions don't roam) */
    mpls_node_input(srv->node, &evil, g_captured.data, g_captured.len, g_now);
    mpls_node_stats(srv->node, &before);
    CHECK(before.dropped_auth == after.dropped_auth + 1);
    /* one bit changed: the tag fails */
    g_captured.data[g_captured.len - 1] ^= 1;
    mpls_node_input(srv->node, &g_captured.from, g_captured.data, g_captured.len, g_now);
    mpls_node_stats(srv->node, &after);
    CHECK(after.dropped_auth + after.dropped_replay >= before.dropped_auth + before.dropped_replay + 1);

    /* HELLOs of the wrong size get no answer at all; a right one gets a smaller answer */
    g_qhead = g_qtail = 0;
    memset(hello, 0, sizeof hello);
    memcpy(hello, "MPLS", 4);
    hello[4] = MPLS_VERSION;
    hello[5] = MPLS_PKT_HELLO;
    mpls_node_input(srv->node, &evil, hello, 95, g_now);
    mpls_node_input(srv->node, &evil, hello, 40, g_now);
    CHECK(g_qhead == g_qtail);
    mpls_node_input(srv->node, &evil, hello, 96, g_now);
    CHECK(g_qtail - g_qhead == 1 && g_q[g_qhead].len < 96);
    g_qhead = g_qtail;
    /* a flood from one address: answers stop at the rate limit (30/s, burst 60) */
    answers = 0;
    for (i = 0; i < 1000; i++) {
        int before_q = g_qtail;
        hello[40] = (uint8_t)i;
        mpls_node_input(srv->node, &evil, hello, 96, g_now);
        answers += g_qtail != before_q;
    }
    g_qhead = g_qtail;
    CHECK(answers <= 61);
    printf("flood: 1000 HELLOs from one address in one instant -> %d answers\n", answers);
    /* an INIT with a made-up cookie: dropped, no session made */
    {
        uint8_t init[200];
        mpls_addr other = ip4(77, 7, 7, 7, 777);
        memset(init, 0x41, sizeof init);
        memcpy(init, "MPLS", 4);
        init[4] = MPLS_VERSION;
        init[5] = MPLS_PKT_INIT;
        mpls_node_stats(srv->node, &before);
        mpls_node_input(srv->node, &other, init, sizeof init, g_now);
        mpls_node_stats(srv->node, &after);
        CHECK(after.dropped_cookie + after.dropped_malformed > before.dropped_cookie + before.dropped_malformed);
        CHECK(after.sessions == before.sessions);
    }
    /* a version-2 HELLO gets a 10-byte VERSION answer, nothing else */
    {
        mpls_addr other = ip4(78, 7, 7, 7, 777);
        hello[4] = 2;
        g_qhead = g_qtail = 0;
        mpls_node_input(srv->node, &other, hello, 96, g_now);
        CHECK(g_qtail == 1 && g_q[0].len == 10 && pkt_type(g_q[0].data, 10) == MPLS_PKT_VERSION);
        g_qhead = g_qtail = 0;
        hello[4] = MPLS_VERSION;
    }
    /* garbage of every size: nothing crashes, nothing answers */
    for (i = 0; i <= 1300; i++) {
        uint8_t junk[1301];
        mpls_addr other = ip4(79, 7, (uint8_t)(i >> 8), (uint8_t)i, 777);
        randombytes_buf(junk, sizeof junk);
        if (i >= 8 && (i & 1)) {
            memcpy(junk, "MPLS", 4);
            junk[4] = MPLS_VERSION;
            junk[5] = (uint8_t)(i % 7 == 0 ? MPLS_PKT_SEALED : (i % 7));
        }
        mpls_node_input(srv->node, &other, junk, (size_t)i, g_now);
        mpls_node_input(host->node, &other, junk, (size_t)i, g_now);
    }
    {
        int big = 0, k;
        for (k = g_qhead; k != g_qtail; k = (k + 1) % QCAP)
            big += g_q[k].len > 96;
        CHECK(big == 0);
    }
    g_qhead = g_qtail = 0;
    CHECK(g_max_unauth_answer_ratio_violations == 0);
}

/* A hostile list server: entries naming private addresses, or one victim many times, are refused by the browser. */
static void test_hostile_list(void)
{
    endpoint *b;
    mpls_addr sa = ip4(44, 1, 1, 1, 27950);
    int i, n;
    net_reset();
    add_server(sa, 0, NULL);
    /* 30 hosts behind one public IP (a big NAT): the server keeps 16 per IP, the browser shows at most 16 */
    for (i = 0; i < 30; i++) {
        endpoint *h = add_client(ip4(46, 1, 1, 1, 4000 + i), sa, g_server_key.pk, 4);
        mpls_server_info info = make_info("nat", 1);
        mpls_node_host(h->node, &info, NULL, 0, 1);
    }
    /* hosts on private addresses (as a list server on the internet would name them) */
    for (i = 0; i < 5; i++) {
        endpoint *h = add_client(ip4(192, 168, 0, 10 + i, 4000), sa, g_server_key.pk, 4);
        mpls_server_info info = make_info("lan", 1);
        mpls_node_host(h->node, &info, NULL, 0, 1);
    }
    b = add_client(ip4(44, 3, 3, 3, 6000), sa, g_server_key.pk, 0);
    run(3000, 20);
    mpls_node_browser_refresh(b->node, MPLS_GAME_COD3, 0, 0);
    CHECK(browse_until_done(b, 30000, 20) == MPLS_BROWSER_DONE);
    n = mpls_node_browser_list(b->node, g_rows, MPLS_MAX_BROWSER);
    for (i = 0; i < n; i++)
        CHECK(g_rows[i].addr.ip[0] == 46);
    CHECK(n == 16);
}

/* Introductions (hole punching) and the relay. */
static void test_punch_and_relay(void)
{
    endpoint *host, *joiner;
    mpls_addr sa = ip4(44, 1, 1, 1, 27950);
    mpls_server_info info = make_info("punch me", 1);
    uint8_t host_pk[32];
    int i, sent_ok = 0;
    mpls_stats st;

    net_reset();
    add_server(sa, 1, NULL);
    host = add_client(ip4(47, 2, 2, 2, 5000), sa, g_server_key.pk, 0);
    joiner = add_client(ip4(47, 3, 3, 3, 6000), sa, g_server_key.pk, 0);
    mpls_node_host(host->node, &info, NULL, 0, 1);
    run(2000, 20);
    /* the joiner learns the host's key from the list */
    mpls_node_browser_refresh(joiner->node, MPLS_GAME_COD3, 0, 0);
    CHECK(browse_until_done(joiner, 10000, 20) == MPLS_BROWSER_DONE);
    CHECK(mpls_node_browser_list(joiner->node, g_rows, 1) == 1);
    memcpy(host_pk, g_rows[0].host_pk, 32);
    CHECK(mpls_node_punch(joiner->node, host_pk) == 0);
    run(3000, 20);
    CHECK(joiner->punched == 1 && host->punched == 1);
    /* the relay */
    CHECK(mpls_node_relay_open(joiner->node, host_pk) == 0);
    run(2000, 20);
    CHECK(joiner->relay_open == 1 && host->relay_open == 1 && joiner->channel == host->channel);
    for (i = 0; i < 10; i++) {
        uint8_t d[200];
        memset(d, i, sizeof d);
        sent_ok += mpls_node_relay_send(joiner->node, joiner->channel, d, sizeof d) == 0;
    }
    run(200, 20);
    CHECK(sent_ok == 10 && host->relay_rx == 10);
    /* over the per-channel byte rate: the relay drops the rest (64 KiB/s, burst 64 KiB at the start) */
    host->relay_rx = 0;
    for (i = 0; i < 400; i++) {
        uint8_t d[1000] = {0};
        mpls_node_relay_send(joiner->node, joiner->channel, d, sizeof d);
    }
    run(100, 100);
    CHECK(host->relay_rx > 0 && host->relay_rx < 140);
    printf("relay: 400 x 1000 bytes at once -> %d delivered (rate cap)\n", host->relay_rx);
    /* a stranger can't send into the channel: it isn't a member */
    {
        endpoint *x = add_client(ip4(47, 9, 9, 9, 7000), sa, g_server_key.pk, 0);
        int before = host->relay_rx;
        CHECK(mpls_node_relay_send(x->node, joiner->channel, "hi", 2) == MPLS_ENOTFOUND);
        run(500, 20);
        CHECK(host->relay_rx == before);
    }
    mpls_node_relay_close(joiner->node, joiner->channel);
    run(500, 20);
    mpls_node_stats(g_ep[0].node, &st);
    CHECK(st.relay_channels == 0);
}

/* A server that restarts (loses every session): hosts and browsers make new sessions by themselves. */
static void test_server_restart(void)
{
    endpoint *srv, *host, *b;
    mpls_addr sa = ip4(44, 1, 1, 1, 27950);
    mpls_server_info info = make_info("survivor", 1);
    mpls_node_config c;
    mpls_stats st;
    net_reset();
    srv = add_server(sa, 0, NULL);
    host = add_client(ip4(44, 2, 2, 2, 5000), sa, g_server_key.pk, 0);
    b = add_client(ip4(44, 3, 3, 3, 6000), sa, g_server_key.pk, 0);
    mpls_node_host(host->node, &info, NULL, 0, 1);
    run(2000, 20);
    mpls_node_destroy(srv->node);
    memset(&c, 0, sizeof c);
    c.roles = MPLS_ROLE_MASTER;
    mpls_limits_server_default(&c.limits);
    c.identity = g_server_key;
    c.callbacks.user = srv;
    c.callbacks.send = net_send;
    srv->node = mpls_node_create(&c, g_now);
    run(40000, 50);
    mpls_node_stats(srv->node, &st);
    CHECK(st.listings == 1);
    mpls_node_browser_refresh(b->node, MPLS_GAME_COD3, 0, 0);
    CHECK(browse_until_done(b, 10000, 20) == MPLS_BROWSER_DONE);
    CHECK(mpls_node_browser_list(b->node, g_rows, 4) == 1);
}

/* Loss: 20% of all packets lost; the browse still completes. */
static uint32_t g_lcg = 12345;
static int tap_lossy(pkt *p)
{
    (void)p;
    g_lcg = g_lcg * 1103515245u + 12345u;
    return (g_lcg >> 16) % 100 >= 20;
}
static void test_loss(void)
{
    endpoint *b;
    mpls_addr sa = ip4(44, 1, 1, 1, 27950);
    int i;
    net_reset();
    add_server(sa, 0, NULL);
    for (i = 0; i < 20; i++) {
        endpoint *h = add_client(ip4(48, 1, 1, (uint8_t)i, 4000), sa, g_server_key.pk, 8);
        mpls_server_info info = make_info("lossy", 1);
        mpls_node_host(h->node, &info, NULL, 0, 1);
    }
    b = add_client(ip4(44, 3, 3, 3, 6000), sa, g_server_key.pk, 0);
    g_tap = tap_lossy;
    run(10000, 20);
    mpls_node_browser_refresh(b->node, MPLS_GAME_COD3, 0, 0);
    CHECK(browse_until_done(b, 60000, 20) == MPLS_BROWSER_DONE);
    CHECK(mpls_node_browser_list(b->node, g_rows, MPLS_MAX_BROWSER) >= 18);
}

/* Bans by key (operator only), per-key listing caps, and the ban-file line parser. */
static mpls_addr g_watch_addr;
static int g_watch_count;
static int tap_watch(pkt *p)
{
    if (mpls_addr_equal(&p->to, &g_watch_addr))
        g_watch_count++;
    return 1;
}

static void test_bans(void)
{
    endpoint *srv, *host, *b, *same[5];
    mpls_addr sa = ip4(44, 1, 1, 1, 27950);
    mpls_stats ss;
    mpls_keypair hk, shared;
    uint8_t pk[32];
    char text[80];
    int n, i;
    static const uint8_t games[5] = {MPLS_GAME_COD3, MPLS_GAME_BRO, MPLS_GAME_FH, MPLS_GAME_WAW, MPLS_GAME_COD2};

    /* the line parser: keys, comments, short, non-hex, glued text */
    mpls_keypair_generate(&hk);
    mpls_key_to_text(hk.pk, text, sizeof text);
    {
        char line[160];
        snprintf(line, sizeof line, "  %s  # cheater\r\n", text);
        CHECK(mpls_ban_line_parse(line, strlen(line), pk) == 1 && !memcmp(pk, hk.pk, 32));
        snprintf(line, sizeof line, "%s", text);
        CHECK(mpls_ban_line_parse(line, strlen(line), pk) == 1);
        snprintf(line, sizeof line, "%sff", text);
        CHECK(mpls_ban_line_parse(line, strlen(line), pk) == 0);
        snprintf(line, sizeof line, "# %s", text);
        CHECK(mpls_ban_line_parse(line, strlen(line), pk) == 0);
        CHECK(mpls_ban_line_parse(text, 63, pk) == 0);   /* short: never reads past len */
        CHECK(mpls_ban_line_parse("", 0, pk) == 0);
        snprintf(line, sizeof line, "%s", text);
        line[10] = 'g';
        CHECK(mpls_ban_line_parse(line, strlen(line), pk) == 0);
    }

    net_reset();
    srv = add_server(sa, 1, NULL);
    host = add_client_ex(ip4(44, 2, 2, 2, 5000), sa, g_server_key.pk, 0, MPLS_GAME_COD3, &hk);
    b = add_client(ip4(44, 3, 3, 3, 6000), sa, g_server_key.pk, 0);
    {
        mpls_server_info info = make_info("Cheater", 2);
        mpls_node_host(host->node, &info, NULL, 0, 1);
    }
    run(2000, 20);
    mpls_node_stats(srv->node, &ss);
    CHECK(ss.listings == 1);
    CHECK(mpls_node_browser_refresh(b->node, MPLS_GAME_COD3, 0, 0) == 0);
    CHECK(browse_until_done(b, 10000, 20) == MPLS_BROWSER_DONE);
    n = mpls_node_browser_list(b->node, g_rows, MPLS_MAX_BROWSER);
    CHECK(n == 1 && !memcmp(g_rows[0].host_pk, hk.pk, 32));   /* the browser shows the key players report */

    /* the operator bans it: the listing goes at once, and its handshakes get no answer at all */
    CHECK(mpls_node_ban(srv->node, hk.pk) == MPLS_OK);
    CHECK(mpls_node_ban(srv->node, hk.pk) == MPLS_OK && mpls_node_ban_count(srv->node) == 1);
    CHECK(mpls_node_is_banned(srv->node, hk.pk));
    mpls_node_stats(srv->node, &ss);
    CHECK(ss.listings == 0 && ss.sessions == 1);   /* only the browser's session is left */
    g_watch_addr = host->addr;
    g_watch_count = 0;
    g_tap = tap_watch;
    run(70000, 50);
    g_tap = NULL;
    mpls_node_stats(srv->node, &ss);
    CHECK(ss.listings == 0 && ss.dropped_banned > 0);
    /* only CHALLENGEs (stateless, smaller than the HELLO) reach it: never an ACCEPT, an error or a list */
    {
        mpls_stats hs;
        mpls_node_stats(host->node, &hs);
        CHECK(g_watch_count > 0 && g_watch_count <= (int)ss.dropped_banned + 10);
    }
    CHECK(mpls_node_browser_refresh(b->node, MPLS_GAME_COD3, 0, 0) == 0);
    {
        const char *reason = "";
        int st = browse_until_done(b, 10000, 20);
        mpls_node_browser_state(b->node, NULL, &reason);
        CHECK(st == MPLS_BROWSER_DONE);
        n = mpls_node_browser_list(b->node, g_rows, MPLS_MAX_BROWSER);
        CHECK(n == 0);
        if (st != MPLS_BROWSER_DONE || n != 0)
            printf("bans: after the ban the browser is in state %d (\"%s\") with %d rows\n", st, reason, n);
    }

    /* unbanned: it comes back by itself (reconnect back-off is at most 60 s) */
    CHECK(mpls_node_unban(srv->node, hk.pk) == MPLS_OK);
    CHECK(mpls_node_unban(srv->node, hk.pk) == MPLS_ENOTFOUND);
    printf("bans: banned handshakes dropped %llu, answers that reached the banned host %d\n",
           (unsigned long long)ss.dropped_banned, g_watch_count);
    run(90000, 50);
    mpls_node_stats(srv->node, &ss);
    CHECK(ss.listings == 1);

    /* a player's own block list: hidden from the browser, and asked nothing */
    CHECK(mpls_node_ban(b->node, hk.pk) == MPLS_OK);
    CHECK(mpls_node_browser_refresh(b->node, MPLS_GAME_COD3, 0, 0) == 0);
    CHECK(browse_until_done(b, 10000, 20) == MPLS_BROWSER_DONE);
    CHECK(mpls_node_browser_list(b->node, g_rows, MPLS_MAX_BROWSER) == 0);
    CHECK(mpls_node_browser_query(b->node, &host->addr, hk.pk) == MPLS_EFULL);
    mpls_node_browser_query(b->node, &host->addr, NULL);   /* by address only: refused when its key shows */
    run(5000, 20);
    CHECK(mpls_node_browser_list(b->node, g_rows, MPLS_MAX_BROWSER) == 0);
    mpls_node_unban(b->node, hk.pk);
    CHECK(mpls_node_browser_refresh(b->node, MPLS_GAME_COD3, 0, 0) == 0);
    CHECK(browse_until_done(b, 10000, 20) == MPLS_BROWSER_DONE);
    CHECK(mpls_node_browser_list(b->node, g_rows, MPLS_MAX_BROWSER) == 1);

    /* a full ban table refuses; it never grows */
    {
        mpls_node_config c;
        mpls_node *small;
        memset(&c, 0, sizeof c);
        c.roles = MPLS_ROLE_MASTER;
        mpls_limits_server_default(&c.limits);
        c.limits.max_sessions = 16;
        c.limits.max_bans = 3;
        c.identity = g_server_key;
        c.callbacks.send = net_send;
        small = mpls_node_create(&c, g_now);
        CHECK(small != NULL);
        for (i = 0; small && i < 4; i++) {
            uint8_t k[32];
            memset(k, i + 1, 32);
            CHECK(mpls_node_ban(small, k) == (i < 3 ? MPLS_OK : MPLS_EFULL));
        }
        mpls_node_destroy(small);
    }

    /* one key: one listing per game (a second copy replaces the first), at most 4 games */
    net_reset();
    srv = add_server(sa, 1, NULL);
    mpls_keypair_generate(&shared);
    for (i = 0; i < 5; i++) {
        mpls_server_info info = make_info("same install", 1);
        same[i] = add_client_ex(ip4(46, 1, 1, (uint8_t)(1 + i), 5000), sa, g_server_key.pk, 0, games[i], &shared);
        mpls_node_host(same[i]->node, &info, NULL, 0, 1);
    }
    run(3000, 20);
    mpls_node_stats(srv->node, &ss);
    CHECK(ss.listings == 4);
    {
        endpoint *copy = add_client_ex(ip4(46, 1, 2, 1, 5000), sa, g_server_key.pk, 0, MPLS_GAME_COD3, &shared);
        mpls_server_info info = make_info("same install again", 1);
        mpls_node_host(copy->node, &info, NULL, 0, 1);
        run(3000, 20);
        mpls_node_stats(srv->node, &ss);
        CHECK(ss.listings == 4);   /* replaced, not added */
    }

    /* the relay refuses an oversized datagram whole */
    {
        static uint8_t big[MPLS_RELAY_MAX_PAYLOAD + 1];
        CHECK(mpls_node_relay_send(same[0]->node, 1, big, sizeof big) == MPLS_ESIZE);
    }
}

int main(void)
{
    if (mpls_init() != MPLS_OK) {
        puts("mpls_test: FAILED (libsodium)");
        return 1;
    }
    g_q = (pkt *)malloc(sizeof(pkt) * QCAP);
    if (!g_q)
        return 1;
    mpls_keypair_generate(&g_server_key);
    if (getenv("MPLS_TEST_ONLY") && !strcmp(getenv("MPLS_TEST_ONLY"), "bans")) {
        test_bans();
        printf("mpls_test (bans only): %d failed\n", g_fail);
        return g_fail != 0;
    }
    if (getenv("MPLS_TEST_ONLY")) {
        test_pages(2100, MPLS_MAX_BROWSER);
        printf("mpls_test (only): %d failed\n", g_fail);
        return g_fail != 0;
    }
    test_codec();
    test_addresses();
    test_list_and_status(20);
    test_list_and_status(250);
    test_frame_rate();
    test_keys();
    test_attacks();
    test_hostile_list();
    test_punch_and_relay();
    test_server_restart();
    test_loss();
    test_bans();
    test_pages(100, 100);
    test_pages(2100, MPLS_MAX_BROWSER);
    net_reset();
    free(g_q);
    printf("mpls_test: %s (%d checks, %d failed)\n", g_fail ? "FAILED" : "passed", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
