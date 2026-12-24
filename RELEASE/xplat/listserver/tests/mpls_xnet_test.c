/* mpls_xnet_test.c: the MPLS adapter (mpls_xnet_udp.c) and the group bridge (mpls_xnet_group.c) against a stand-in
 * of the shared layer's socket and group hooks, with a real MPLS list server and a real peer node in memory.
 *   A. an introduced, punched peer is NEVER admitted by MPLS (anyone can ask for an introduction): the only admit
 *      is the configured list server's; the punch goes to the group code with the peer's key;
 *   B. the shared socket: "XNG" goes to the group hook, other magics and anything over 1400 bytes are dropped,
 *      "MPLS" junk reaches the node and is refused there;
 *   C. relay: a channel the group refuses is closed and the game is never told; relayed bytes go to the group code
 *      only, never to the game's own callbacks; a frame over 1100 bytes is refused whole (MPLS_ESIZE);
 *   D. the bridge refuses a second start, and an identity whose public key doesn't match its secret.
 * The stand-in layer has no sockets, so this runs the same on Linux and under Wine.
 * [mp-listserver] 2026-12-15. Project code, MIT. */
#include "mpls/mpls.h"
#include "mpls/mpls_xnet_group.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_fail, g_checks;
#define CHECK(c)                                                                         \
    do {                                                                                 \
        g_checks++;                                                                      \
        if (!(c)) {                                                                      \
            g_fail++;                                                                    \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);                 \
        }                                                                                \
    } while (0)

/* ---- the network: three endpoints, one queue ---- */
typedef struct pkt { mpls_addr from, to; size_t len; uint8_t d[1500]; } pkt;
#define QCAP 4096
static pkt q[QCAP];
static int qh, qt;
static mpls_addr A_SERVER, A_X, A_PEER;
static mpls_node *g_server, *g_peer;

static void enqueue(const mpls_addr *from, const mpls_addr *to, const uint8_t *d, size_t n)
{
    pkt *p = &q[qt];
    if ((qt + 1) % QCAP == qh || n > sizeof p->d)
        return;
    p->from = *from, p->to = *to, p->len = n;
    memcpy(p->d, d, n);
    qt = (qt + 1) % QCAP;
}
static void server_send(void *u, const mpls_addr *to, const uint8_t *d, size_t n) { (void)u; enqueue(&A_SERVER, to, d, n); }
static void peer_send(void *u, const mpls_addr *to, const uint8_t *d, size_t n) { (void)u; enqueue(&A_PEER, to, d, n); }

/* ---- the stand-in layer ---- */
struct xnet_udp_socket { int open; };
static struct xnet_udp_socket g_sock;
static pkt inbox[64];
static int inbox_n;
static int admits_total, admits_not_server, lan_reports;

int xnet_udp_host_open(uint16_t port, xnet_udp_socket **out) { (void)port; g_sock.open = 1; *out = &g_sock; return XNET_UDP_OK; }
void xnet_udp_close(xnet_udp_socket *s) { if (s) s->open = 0; }
int xnet_udp_send(xnet_udp_socket *s, const void *data, size_t size, const xnet_udp_addr *to)
{
    mpls_addr t;
    (void)s;
    memset(&t, 0, sizeof t);
    t.family = 4;
    memcpy(t.ip, &to->ip, 4);
    t.port = to->port;
    enqueue(&A_X, &t, (const uint8_t *)data, size);
    return (int)size;
}
int xnet_udp_recv(xnet_udp_socket *s, void *data, size_t size, xnet_udp_addr *from, int timeout_ms)
{
    pkt *p;
    (void)s, (void)timeout_ms;
    while (inbox_n > 0) {
        p = &inbox[0];
        if (p->len > size) {   /* the real layer drops it whole */
            memmove(inbox, inbox + 1, sizeof inbox[0] * (size_t)--inbox_n);
            continue;
        }
        memcpy(data, p->d, p->len);
        memcpy(&from->ip, p->from.ip, 4);
        from->port = p->from.port;
        {
            int n = (int)p->len;
            memmove(inbox, inbox + 1, sizeof inbox[0] * (size_t)--inbox_n);
            return n;
        }
    }
    return -XNET_UDP_EWOULDBLOCK;
}
int xnet_udp_admit(const xnet_udp_addr *peer, int seconds)
{
    (void)seconds;
    admits_total++;
    if (memcmp(&peer->ip, A_SERVER.ip, 4) || peer->port != A_SERVER.port)
        admits_not_server++;
    return XNET_UDP_OK;
}
void xnet_udp_lan_report(const xnet_udp_server *server) { (void)server; lan_reports++; }
size_t xnet_udp_clean_text(const char *in, size_t in_size, char *out, size_t out_size, size_t max_bytes)
{
    size_t n = in_size < max_bytes ? in_size : max_bytes;
    if (!out_size)
        return 0;
    if (n >= out_size)
        n = out_size - 1;
    memcpy(out, in, n);
    out[n] = 0;
    return n;
}

/* group hooks */
static mpls_keypair g_xkey;
static int identity_mismatch;
static const xnet_udp_group_transport *g_tr;
static xnet_udp_group_transport g_tr_copy;
static int grp_input, grp_punched, grp_relay_open, grp_relay_data, grp_relay_closed, grp_accept_relay;
static uint8_t grp_punched_key[32];
static uint32_t grp_channel;

int xnet_udp_group_identity(uint8_t public_key[32], uint8_t secret_key[32])
{
    memcpy(public_key, g_xkey.pk, 32);
    memcpy(secret_key, g_xkey.sk, 32);
    if (identity_mismatch)
        public_key[0] ^= 1;
    return XNET_UDP_OK;
}
void xnet_udp_group_set_transport(const xnet_udp_group_transport *t, xnet_udp_socket *host_socket)
{
    (void)host_socket;
    if (t) {
        g_tr_copy = *t;
        g_tr = &g_tr_copy;
    } else {
        g_tr = NULL;
    }
}
int xnet_udp_group_input(const xnet_udp_addr *from, const void *frame, size_t size)
{
    (void)from, (void)frame;
    grp_input++;
    return size >= 3 ? XNET_UDP_OK : -1;
}
int xnet_udp_group_punched(const xnet_udp_addr *peer, const uint8_t peer_key[32])
{
    (void)peer;
    grp_punched++;
    memcpy(grp_punched_key, peer_key, 32);
    return -1;   /* not a member we expect: the layer refuses it (and admits nothing) */
}
int xnet_udp_group_relay_open(uint32_t channel, const uint8_t peer_key[32])
{
    (void)peer_key;
    grp_relay_open++;
    grp_channel = channel;
    return grp_accept_relay ? XNET_UDP_OK : -1;
}
int xnet_udp_group_relay_data(uint32_t channel, const void *frame, size_t size)
{
    (void)channel, (void)frame, (void)size;
    grp_relay_data++;
    return XNET_UDP_OK;
}
void xnet_udp_group_relay_closed(uint32_t channel) { (void)channel; grp_relay_closed++; }

/* the game's own callbacks: relay events must never reach them */
static int game_relay_open, game_relay_data, game_punched;
static void game_on_relay_open(void *u, uint32_t c, const uint8_t pk[32]) { (void)u, (void)c, (void)pk; game_relay_open++; }
static void game_on_relay_data(void *u, uint32_t c, const uint8_t *d, size_t n) { (void)u, (void)c, (void)d, (void)n; game_relay_data++; }
static void game_on_punched(void *u, const mpls_addr *a, const uint8_t pk[32]) { (void)u, (void)a, (void)pk; game_punched++; }
static void game_send(void *u, const mpls_addr *to, const uint8_t *d, size_t n) { (void)u, (void)to, (void)d, (void)n; }

static mpls_xnet g_x;

/* move every queued packet; X's go to its stand-in socket inbox and are read by mpls_xnet_pump */
static void step(void)
{
    int guard = 0;
    uint64_t now = mpls_now_ms();
    while (qh != qt && guard++ < QCAP) {
        pkt *p = &q[qh];
        qh = (qh + 1) % QCAP;
        if (mpls_addr_equal(&p->to, &A_SERVER))
            mpls_node_input(g_server, &p->from, p->d, p->len, now);
        else if (mpls_addr_equal(&p->to, &A_PEER))
            mpls_node_input(g_peer, &p->from, p->d, p->len, now);
        else if (mpls_addr_equal(&p->to, &A_X) && inbox_n < 64)
            inbox[inbox_n++] = *p;
    }
    mpls_xnet_pump(&g_x);
    mpls_node_update(g_server, now);
    mpls_node_update(g_peer, now);
}
static void run_ms(int ms)
{
    uint64_t end = mpls_now_ms() + (uint64_t)ms;
    while (mpls_now_ms() < end)
        step();
}
static void inject(const mpls_addr *from, const uint8_t *d, size_t n)
{
    if (inbox_n < 64 && n <= sizeof inbox[0].d) {
        inbox[inbox_n].from = *from, inbox[inbox_n].to = A_X, inbox[inbox_n].len = n;
        memcpy(inbox[inbox_n].d, d, n);
        inbox_n++;
    }
}

int main(void)
{
    mpls_node_config c;
    mpls_keypair skey, pkey;
    mpls_server_info info;
    mpls_stats st;
    int i;

    if (mpls_init() != MPLS_OK)
        return 1;
    mpls_addr_parse("44.1.1.1:27950", 0, &A_SERVER);
    mpls_addr_parse("44.2.2.2:5000", 0, &A_X);
    mpls_addr_parse("44.3.3.3:6000", 0, &A_PEER);
    mpls_keypair_generate(&skey);
    mpls_keypair_generate(&pkey);
    mpls_keypair_generate(&g_xkey);

    memset(&c, 0, sizeof c);
    c.roles = MPLS_ROLE_MASTER | MPLS_ROLE_RELAY;
    mpls_limits_server_default(&c.limits);
    c.limits.max_sessions = 64;
    c.identity = skey;
    c.callbacks.send = server_send;
    g_server = mpls_node_create(&c, mpls_now_ms());

    memset(&c, 0, sizeof c);
    c.roles = MPLS_ROLE_CLIENT;
    c.game = MPLS_GAME_BRO;
    mpls_limits_client_default(&c.limits);
    c.identity = pkey;
    c.server = A_SERVER;
    memcpy(c.server_pk, skey.pk, 32);
    c.server_pk_known = 1;
    c.callbacks.send = peer_send;
    g_peer = mpls_node_create(&c, mpls_now_ms());
    CHECK(g_server && g_peer);

    /* X: the game, through the bridge; its identity comes from the layer (the config's is ignored) */
    memset(&c, 0, sizeof c);
    c.roles = MPLS_ROLE_CLIENT;
    c.game = MPLS_GAME_BRO;
    mpls_limits_client_default(&c.limits);
    mpls_keypair_generate(&c.identity);
    c.server = A_SERVER;
    memcpy(c.server_pk, skey.pk, 32);
    c.server_pk_known = 1;
    c.callbacks.send = game_send;
    c.callbacks.on_relay_open = game_on_relay_open;
    c.callbacks.on_relay_data = game_on_relay_data;
    c.callbacks.on_punched = game_on_punched;

    /* D: an identity whose public key doesn't match its secret: nothing starts */
    identity_mismatch = 1;
    CHECK(mpls_xnet_group_start(&g_x, &c, 0) != MPLS_OK);
    identity_mismatch = 0;
    CHECK(mpls_xnet_group_start(&g_x, &c, 0) == MPLS_OK);
    {
        mpls_xnet second;
        CHECK(mpls_xnet_group_start(&second, &c, 0) == MPLS_EBUSY);
    }
    CHECK(admits_total == 1 && admits_not_server == 0);   /* only the configured list server */

    memset(&info, 0, sizeof info);
    info.game_port = 3074;
    info.max_players = 8;
    snprintf(info.name, sizeof info.name, "bro host");
    CHECK(mpls_node_host(g_x.node, &info, NULL, 0, 1) == MPLS_OK);
    run_ms(300);
    mpls_node_stats(g_server, &st);
    CHECK(st.listings == 1);

    /* A: the peer asks for an introduction to X's key (anyone can): X is punched, but admits nobody */
    CHECK(mpls_node_punch(g_peer, g_xkey.pk) == MPLS_OK);
    run_ms(1500);
    CHECK(g_x.punched_seen >= 1);
    CHECK(grp_punched >= 1 && !memcmp(grp_punched_key, pkey.pk, 32));   /* handed over with the peer's key */
    CHECK(admits_not_server == 0);
    printf("A: punched %llu, group told %d, admits of non-server addresses %d\n",
           (unsigned long long)g_x.punched_seen, grp_punched, admits_not_server);

    /* B: the shared socket's demux */
    {
        static uint8_t big[1401];
        uint8_t xng[40] = {'X', 'N', 'G', 1}, junk[40] = {'J', 'U', 'N', 'K'}, mjunk[40] = {'M', 'P', 'L', 'S', 1, 0x10};
        mpls_stats before, after;
        uint64_t unknown0 = g_x.dropped_unknown;
        int in0 = grp_input;
        memcpy(big, "XNG", 3);
        mpls_node_stats(g_x.node, &before);
        inject(&A_PEER, xng, sizeof xng);
        inject(&A_PEER, junk, sizeof junk);
        inject(&A_PEER, big, sizeof big);           /* over 1400: dropped whole, never cut to 1400 */
        inject(&A_PEER, big, 2);                    /* "XN": too short for the magic */
        inject(&A_PEER, mjunk, sizeof mjunk);
        mpls_xnet_pump(&g_x);
        mpls_node_stats(g_x.node, &after);
        CHECK(grp_input == in0 + 1);
        CHECK(g_x.dropped_unknown == unknown0 + 3);   /* JUNK, "XN" and the 1401-byte one (dropped whole, not cut) */
        CHECK(after.rx_packets == before.rx_packets + 1 && after.dropped_malformed + after.dropped_auth >
                                                             before.dropped_malformed + before.dropped_auth);
    }

    /* C: relay. The group refuses the first channel: it is closed and the game never hears of it */
    CHECK(g_tr != NULL);
    grp_accept_relay = 0;
    if (g_tr)
        CHECK(g_tr->reach(g_tr->user, pkey.pk, 1) == MPLS_OK);
    CHECK(mpls_node_relay_open(g_peer, g_xkey.pk) == MPLS_OK);
    run_ms(1500);
    CHECK(grp_relay_open >= 1);
    CHECK(game_relay_open == 0);
    {
        static uint8_t frame[1101];
        memcpy(frame, "XNG", 3);
        if (g_tr) {
            CHECK(g_tr->relay_send(g_tr->user, grp_channel, frame, 1101) == MPLS_ESIZE);   /* never split */
            CHECK(g_tr->relay_send(g_tr->user, grp_channel, frame, 1100) == MPLS_ENOTFOUND);  /* closed */
        }
    }
    /* now accepted: bytes from the peer reach the group code only */
    grp_accept_relay = 1;
    if (g_tr)
        CHECK(g_tr->reach(g_tr->user, pkey.pk, 1) == MPLS_OK);
    CHECK(mpls_node_relay_open(g_peer, g_xkey.pk) == MPLS_OK);
    run_ms(1500);
    {
        int before = grp_relay_data;
        uint8_t data[64] = {'X', 'N', 'G'};
        uint32_t peer_channel = grp_channel;   /* the relay gives both ends the same channel number */
        for (i = 0; i < 3; i++)
            mpls_node_relay_send(g_peer, peer_channel, data, sizeof data);
        run_ms(500);
        CHECK(grp_relay_data > before);
        CHECK(game_relay_data == 0);
        CHECK(game_relay_open == 0);
        printf("C: group relay opens %d, relayed frames to the group %d, to the game %d\n", grp_relay_open,
               grp_relay_data, game_relay_data);
    }

    mpls_xnet_group_stop(&g_x);
    CHECK(g_tr == NULL);
    mpls_node_destroy(g_server);
    mpls_node_destroy(g_peer);
    printf("mpls_xnet_test: %s (%d checks, %d failed)\n", g_fail ? "FAILED" : "passed", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
