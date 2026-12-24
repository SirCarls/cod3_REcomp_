/* xnet_udp.c: the shared native network layer (xnet_udp.h), LAN and direct-connect part. Host UDP sockets on POSIX
 * (Linux, macOS) and Winsock (Windows; the same under Wine); every error is a Winsock number on every host.
 *
 * [waw-decomp/bro1-native1] 2026-12-14. Design from CoD3's SDK patches 0025 (host sockets, broadcast, non-blocking,
 * Winsock errors), 0209 (a loopback net_interface is that copy's address; broadcasts also go as unicast to each named
 * peer; with a loopback address the real broadcast is skipped) and 0211 (LAN only, plus named peers), re-written here
 * for the original Xbox ports; nothing copied.
 * Groups (MP-SAFETY-INFRA 4.7): a direct-connect group works (xnet_udp_group_join with direct, xnet_udp_group_host
 * with no meeting server): members meet by HELLO over the game socket itself (one NAT mapping, the CoD3 lane's ask
 * c), each member is a stand-in address 10.88.0.n to the game, and every packet between members is an XNG frame
 * sealed with that pair's session keys; a frame that doesn't open is dropped and counted, never seen by the game.
 * Invite codes through a meeting server and the relay come with the CODM group messages: until then those calls
 * answer XNET_UDP_ENOTREADY. Project code, MIT. */
#include "xplat/xnet_udp.h"
#include "xplat/xnative_clock.h"
#include "xnet_udp_crypto.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET sock_t;
#define SOCK_NONE INVALID_SOCKET
#define sock_close closesocket
typedef CRITICAL_SECTION lock_t;
#define lock_init(l) InitializeCriticalSection(l)
#define lock_free(l) DeleteCriticalSection(l)
#define lock_take(l) EnterCriticalSection(l)
#define lock_give(l) LeaveCriticalSection(l)
#else
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <pthread.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
typedef int sock_t;
#define SOCK_NONE (-1)
#define sock_close close
typedef pthread_mutex_t lock_t;
#define lock_init(l) pthread_mutex_init(l, NULL)
#define lock_free(l) pthread_mutex_destroy(l)
#define lock_take(l) pthread_mutex_lock(l)
#define lock_give(l) pthread_mutex_unlock(l)
#endif

#define MOST_PEERS   32
#define MOST_ADMITS  64
#define MOST_SERVERS 128
#define LAN_TTL_MS   30000u     /* an entry not heard from for this long leaves the list */
#define REQUERY_MS   5000u      /* an open browser asks again this often (by elapsed time, not by calls) */

/* One sender's packets in the current one-second window (see XNET_UDP_FLOOD_*). */
typedef struct flood_entry {
    uint32_t ip;
    uint16_t port;
    uint64_t window_ms;
    uint32_t count;
} flood_entry;

struct xnet_udp_socket {
    sock_t fd;
    int nonblocking;
    int host_side;              /* the layer's own socket: never filtered by the game's peer rules */
    uint16_t game_port;         /* the port the game asked for (before port_offset); 0 = not bound or any */
    int bound;                  /* it has a local address (its own bind, or the first send's) */
    int vdp;                    /* XNET_UDP_VDP or _LE: every datagram's 2-byte length is checked both ways */
    flood_entry flood[XNET_UDP_FLOOD_TRACKED];
    int flood_used;
};

/* 1 = let it through. Per socket, so one flooded port doesn't starve another. Bounded table, no allocation. */
/* game_rate: a group member's frames on the host socket (MPLS punched path) carry game traffic, so they get the game
 * sockets' rate; everyone else on the host socket gets the host rate */
static int flood_allow(xnet_udp_socket *s, uint32_t ip, uint16_t port, uint64_t now, int game_rate)
{
    uint32_t most = s->host_side && !game_rate ? XNET_UDP_FLOOD_HOST_PER_SECOND : XNET_UDP_FLOOD_GAME_PER_SECOND;
    int i, stalest = 0;

    for (i = 0; i < s->flood_used; i++) {
        flood_entry *e = &s->flood[i];

        if (e->ip == ip && e->port == port) {
            if (now - e->window_ms >= 1000u) {
                e->window_ms = now;
                e->count = 0;
            }
            return ++e->count <= most;
        }
        if (s->flood[i].window_ms < s->flood[stalest].window_ms)
            stalest = i;
    }
    i = s->flood_used < XNET_UDP_FLOOD_TRACKED ? s->flood_used++ : stalest;
    s->flood[i].ip = ip;
    s->flood[i].port = port;
    s->flood[i].window_ms = now;
    s->flood[i].count = 1;
    return 1;
}

static struct {
    int up;
    lock_t lock;
    uint32_t iface;             /* network order; 0 = any */
    int loopback;               /* net_interface is 127.x: broadcasts go only as unicast to named peers (0209) */
    int lan_only;
    xnet_udp_addr peers[MOST_PEERS];
    int peer_count;
    struct { uint32_t ip; uint64_t until_ms; } admits[MOST_ADMITS];   /* until_ms 0 = until cleanup */
    int admit_count;
    uint16_t port_offset;
    xnet_udp_stats stats;
    /* LAN list and browser */
    xnet_udp_server servers[MOST_SERVERS];
    int server_count;
    void (*on_entry)(const xnet_udp_server *, void *);
    void *on_entry_user;
    void (*refresh_hook)(void);
    /* PC-style query (CODL) */
    xnet_udp_socket *query_sock;    /* asks, and reads the answers */
    xnet_udp_socket *answer_sock;   /* bound to XNET_UDP_LAN_QUERY_PORT while hosting */
    int querying;
    char query_game[XNET_UDP_LAN_MAX_FIELD + 1];
    uint32_t query_nonce;
    uint64_t query_sent_ms;
    int hosting;
    xnet_udp_lan_info host_info;
    xnet_udp_reply_limit reply_limit;
    /* join */
    int join_state, join_reason;
    int (*add_host)(const xnet_udp_addr *, void *);
    void *add_host_user;
    /* groups */
    char key_dir[512];
    char build[XNET_HELLO_BUILD + 1];
    int group_on;               /* joined or hosting a group */
    int group_hosting;          /* direct hosting: HELLOs from new addresses are taken (up to MOST_MEMBERS) */
    int have_identity;
    xnet_crypto_identity me;
    struct group_member {
        int used;
        xnet_udp_addr real;     /* where the member really is (ip, the port its frames come from) */
        uint32_t standin;       /* 10.88.0.n, network order: what the game sees */
        int has_session;
        int confirmed;          /* a sealed frame from it has opened: it really holds the key at that address */
        uint8_t my_salt[XNET_CRYPTO_SALT];
        uint8_t peer_salt[XNET_CRYPTO_SALT];
        uint8_t peer_key[XNET_CRYPTO_KEY];
        xnet_crypto_session session;
        /* A HELLO with a new salt from a member we already have (it restarted) makes a pending session from a fresh
         * salt of ours; it replaces the current one only when a frame opens under it. A replayed old HELLO so can't
         * reset the replay window, and old frames can't open under keys that include a salt we never used before. */
        int has_pending;
        uint8_t pending_my_salt[XNET_CRYPTO_SALT], pending_peer_salt[XNET_CRYPTO_SALT];
        xnet_crypto_session pending;
        uint64_t last_heard_ms, last_hello_ms, last_sent_ms;
        xnet_udp_socket *sock; /* the game socket that last talked to it (keep-alives go from it) */
        /* joined by key (invite, listing, relay, punch): a HELLO with another key is refused, with no fallback */
        int pinned;
        uint8_t expect_key[XNET_CRYPTO_KEY];
        int via_host;           /* `real` is reached from the MPLS host socket (punched), not a game socket */
        int direct_ok;          /* a frame from `real` opened: the direct path works */
        int has_cand;           /* a punched address that replaces `real` once a frame from it opens */
        xnet_udp_addr cand;
        int relay_bound;        /* a relay channel to it is open */
        uint32_t relay_channel;
        int want_reach;         /* 1 = ask the service for a punch, 2 = for a relay (done outside the lock) */
        int asked_relay;
        uint64_t joined_ms;
    } members[16];
    uint8_t banned[16][XNET_CRYPTO_KEY];
    int banned_count;
    /* the MPLS glue (xnet_udp_group_set_transport) */
    int have_tr;
    xnet_udp_group_transport tr;
    xnet_udp_socket *host_sock;
    /* DATA that opened from the host socket or a relay, waiting for the game socket of its port */
    struct group_inbound {
        uint16_t dst;
        uint16_t len;
        xnet_udp_addr from;
        uint8_t data[XNET_CRYPTO_MAX_PAYLOAD];
    } inq[32];
    int inq_count;
    /* relay frames waiting to go out once the lock is released (the relay's send re-enters xnet_udp_send) */
    struct group_outbound {
        uint32_t channel;
        uint16_t len;
        uint8_t frame[XNET_UDP_RELAY_MAX_FRAME];
    } outq[16];
    int outq_count;
} g;

#define MOST_MEMBERS 16
#define GROUP_HELLO_GAP_MS   500u     /* HELLOs to one member at most twice a second */
#define GROUP_KEEPALIVE_MS   5000u
#define GROUP_TIMEOUT_MS     30000u   /* a member not heard for this long is dropped */
#define GROUP_UNCONFIRMED_MS 5000u    /* a member whose sealed frames never arrive is dropped sooner: HELLOs from forged
                                       * source addresses can't hold the member table for long */
#define GROUP_INNER          4u       /* inside a DATA frame: destination port u16, source port u16 (game ports) */
#define GROUP_PUNCH_WAIT_MS  3000u    /* a joiner by key asks for the relay when no direct frame opened by then */
enum { PATH_GAME, PATH_HOST, PATH_RELAY };   /* where a frame came in */
#if XNET_UDP_RELAY_MAX_DATA != XNET_UDP_RELAY_MAX_FRAME - XNET_CRYPTO_HEAD - XNET_CRYPTO_TAG - GROUP_INNER
#error XNET_UDP_RELAY_MAX_DATA must match the frame layout
#endif

static uint64_t now_ms(void)
{
    return xnative_monotonic_100ns() / 10000u;
}

/* ---- errors: Winsock numbers everywhere ---- */
static int last_error(void)
{
#if defined(_WIN32)
    return WSAGetLastError();
#else
    switch (errno) {
    case EINTR: return XNET_UDP_EINTR;
    case EACCES: case EPERM: return XNET_UDP_EACCES;
    case EAGAIN:
#if EWOULDBLOCK != EAGAIN
    case EWOULDBLOCK:
#endif
        return XNET_UDP_EWOULDBLOCK;
    case EMSGSIZE: return XNET_UDP_EMSGSIZE;
    case EADDRINUSE: return XNET_UDP_EADDRINUSE;
    case EADDRNOTAVAIL: return XNET_UDP_EADDRNOTAVAIL;
    case ENETDOWN: return XNET_UDP_ENETDOWN;
    case ENETUNREACH: return XNET_UDP_ENETUNREACH;
    case ECONNRESET: case ECONNREFUSED: return XNET_UDP_ECONNRESET;
    case EHOSTUNREACH: return XNET_UDP_EHOSTUNREACH;
    default: return XNET_UDP_EINVAL;
    }
#endif
}

/* ---- addresses ---- */
static int parse_ipv4(const char *text, uint32_t *ip_out)
{
    struct in_addr a;

    if (!text || inet_pton(AF_INET, text, &a) != 1)
        return 0;
    *ip_out = a.s_addr;
    return 1;
}

/* "host[:port]" (an IPv4 address or a name); port 0 when none given */
static int parse_host_port(const char *text, xnet_udp_addr *out)
{
    char host[256];
    const char *colon = strrchr(text, ':');
    size_t n = colon ? (size_t)(colon - text) : strlen(text);
    struct addrinfo hints, *res = NULL;
    long port = 0;

    if (n == 0 || n >= sizeof host)
        return 0;
    memcpy(host, text, n);
    host[n] = '\0';
    if (colon) {
        char *end;

        port = strtol(colon + 1, &end, 10);
        if (*end || port <= 0 || port > 65535)
            return 0;
    }
    out->port = (uint16_t)port;
    if (parse_ipv4(host, &out->ip))
        return 1;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    if (getaddrinfo(host, NULL, &hints, &res) != 0 || !res)
        return 0;
    out->ip = ((struct sockaddr_in *)res->ai_addr)->sin_addr.s_addr;
    freeaddrinfo(res);
    return 1;
}

int xnet_udp_resolve(const char *text, xnet_udp_addr *out)
{
    xnet_udp_addr a;
    const char *colon;
    char *end;

    if (!text || !out || !*text || strlen(text) > 255)
        return XNET_UDP_EINVAL;
    colon = strrchr(text, ':');
    if (colon && (strtol(colon + 1, &end, 10) <= 0 || *end || colon[1] == '\0'))
        return XNET_UDP_EINVAL;
    if (!parse_host_port(text, &a))
        return colon && (strtol(colon + 1, &end, 10) > 65535) ? XNET_UDP_EINVAL : XNET_UDP_EHOSTUNREACH;
    *out = a;
    return XNET_UDP_OK;
}

static void to_sockaddr(const xnet_udp_addr *a, struct sockaddr_in *sa)
{
    memset(sa, 0, sizeof *sa);
    sa->sin_family = AF_INET;
    sa->sin_addr.s_addr = a->ip;
    sa->sin_port = htons(a->port);
}

/* [waw-decomp/bro1-native1] 2026-12-15 The consoles' own ports below 1024 (Big Red One plays on port 1000) are
 * reserved on Linux: a normal program can't bind them. So on the wire a game's port 1-1023 is 30001-31023, on every
 * system, and the game keeps seeing its own number. Only game sockets: the layer's host sockets use real ports. */
#define LOW_PORT_BASE   30000u

static uint16_t wire_port(uint16_t port)
{
    return port && port < 1024u ? (uint16_t)(port + LOW_PORT_BASE) : port;
}

static uint16_t game_port_of(uint16_t wire)
{
    return wire > LOW_PORT_BASE && wire < LOW_PORT_BASE + 1024u ? (uint16_t)(wire - LOW_PORT_BASE) : wire;
}

static void addr_text(const xnet_udp_addr *a, char *out, size_t size)
{
    const uint8_t *b = (const uint8_t *)&a->ip;

    snprintf(out, size, "%u.%u.%u.%u:%u", b[0], b[1], b[2], b[3], a->port);
}

static int is_standin(uint32_t ip)
{
    return (ntohl(ip) & XNET_UDP_STANDIN_MASK) == XNET_UDP_STANDIN_NET;
}

/* The local network, as 0211 lets it in: loopback, the private ranges, link-local, and this interface's /24. */
static int is_local(uint32_t ip)
{
    uint32_t h = ntohl(ip);

    if ((h >> 24) == 127 || (h >> 24) == 10 || (h >> 20) == (172u << 4 | 1) || (h >> 16) == (192u << 8 | 168) ||
        (h >> 16) == (169u << 8 | 254))
        return 1;
    return g.iface && (h >> 8) == (ntohl(g.iface) >> 8);
}

/* Who may reach the game (caller holds the lock). */
static int allowed(uint32_t ip)
{
    uint64_t now = now_ms();
    int i;

    /* while a group is on, the internet reaches the game only as sealed member frames: plain packets only from the
     * local network and named peers, whatever net_lan_only says. Admitted addresses (xnet_udp_admit) don't count
     * then: an introduction by the list service (anyone can ask for one) must never open plain game traffic. */
    if ((!g.lan_only && !g.group_on) || is_local(ip))
        return 1;
    for (i = 0; i < g.peer_count; i++)
        if (g.peers[i].ip == ip)
            return 1;
    for (i = 0; !g.group_on && i < g.admit_count; i++)
        if (g.admits[i].ip == ip && (!g.admits[i].until_ms || g.admits[i].until_ms > now))
            return 1;
    return 0;
}

/* ---- start-up ---- */
static void add_named_peers(const char *list)
{
    char item[64];
    const char *p = list;

    while (p && *p && g.peer_count < MOST_PEERS) {
        const char *comma = strchr(p, ',');
        size_t n = comma ? (size_t)(comma - p) : strlen(p);
        xnet_udp_addr a;

        while (n && (*p == ' ')) {
            p++;
            n--;
        }
        if (n && n < sizeof item) {
            memcpy(item, p, n);
            item[n] = '\0';
            if (parse_host_port(item, &a))
                g.peers[g.peer_count++] = a;
            else
                fprintf(stderr, "[xnet] named peer \"%s\" isn't an address: left out\n", item);
        }
        p = comma ? comma + 1 : NULL;
    }
}

int xnet_udp_startup(const xnet_udp_config *config)
{
#if defined(_WIN32)
    WSADATA wsa;

    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
        return XNET_UDP_ENOTREADY;
#endif
    if (g.up)
        return XNET_UDP_OK;
    memset(&g, 0, sizeof g);
    lock_init(&g.lock);
    if (config) {
        if (config->interface_ip && *config->interface_ip && !parse_ipv4(config->interface_ip, &g.iface))
            fprintf(stderr, "[xnet] net_interface \"%s\" isn't an IPv4 address: any address used\n",
                    config->interface_ip);
        g.lan_only = config->lan_only;
        g.port_offset = config->port_offset;
        if (config->key_dir)
            snprintf(g.key_dir, sizeof g.key_dir, "%s", config->key_dir);
        snprintf(g.build, sizeof g.build, "%s", config->build_id ? config->build_id : "");
        add_named_peers(config->named_peers);
    }
    g.loopback = g.iface && (ntohl(g.iface) >> 24) == 127;
    xnet_udp_reply_limit_init(&g.reply_limit);
    g.up = 1;
    fprintf(stderr, "[xnet] up: interface %s%s, %s, %d named peer(s), port offset %u\n",
            g.iface ? config->interface_ip : "any", g.loopback ? " (loopback: broadcasts go to named peers)" : "",
            g.lan_only ? "LAN only" : "any address", g.peer_count, g.port_offset);
    return XNET_UDP_OK;
}

void xnet_udp_cleanup(void)
{
    if (!g.up)
        return;
    xnet_udp_lan_cancel();
    xnet_udp_lan_set_host_info(NULL);
    xnet_udp_group_leave();
    {   /* the identity's secret keys and the member sessions don't outlive the layer */
        volatile uint8_t *w = (volatile uint8_t *)&g.me;
        size_t i;

        for (i = 0; i < sizeof g.me; i++)
            w[i] = 0;
        g.have_identity = 0;
    }
    g.up = 0;
    lock_free(&g.lock);
#if defined(_WIN32)
    WSACleanup();
#endif
}

/* The first IPv4 address of a network interface that is up and isn't loopback, or 0: for a LAN without a gateway (two
 * PCs on one cable or switch), where the system has no route to look up. */
static uint32_t first_interface_address(void)
{
    uint32_t found = 0;
#if defined(_WIN32)
    INTERFACE_INFO list[32];
    DWORD bytes = 0;
    sock_t fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);

    if (fd == SOCK_NONE)
        return 0;
    if (WSAIoctl(fd, SIO_GET_INTERFACE_LIST, NULL, 0, list, sizeof list, &bytes, NULL, NULL) == 0)
        for (DWORD i = 0; i < bytes / sizeof list[0] && !found; i++)
            if ((list[i].iiFlags & IFF_UP) && !(list[i].iiFlags & IFF_LOOPBACK))
                found = list[i].iiAddress.AddressIn.sin_addr.s_addr;
    sock_close(fd);
#else
    struct ifaddrs *list, *i;

    if (getifaddrs(&list) != 0)
        return 0;
    for (i = list; i && !found; i = i->ifa_next)
        if (i->ifa_addr && i->ifa_addr->sa_family == AF_INET && (i->ifa_flags & IFF_UP) &&
            !(i->ifa_flags & IFF_LOOPBACK))
            found = ((const struct sockaddr_in *)(const void *)i->ifa_addr)->sin_addr.s_addr;
    freeifaddrs(list);
#endif
    return found;
}

int xnet_udp_local_addr(xnet_udp_addr *out)
{
    out->port = xnet_udp_game_port();
    out->ip = g.iface;
    if (!out->ip) {
        /* the address the system would send from: a UDP "connect" only looks the route up, nothing is sent */
        sock_t fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        struct sockaddr_in sa;
        socklen_t len = sizeof sa;

        if (fd == SOCK_NONE)
            return last_error();
        memset(&sa, 0, sizeof sa);
        sa.sin_family = AF_INET;
        sa.sin_port = htons(9);
        sa.sin_addr.s_addr = htonl(0xC0000201u);   /* 192.0.2.1, a documentation address */
        if (connect(fd, (struct sockaddr *)&sa, sizeof sa) == 0 && getsockname(fd, (struct sockaddr *)&sa, &len) == 0)
            out->ip = sa.sin_addr.s_addr;
        sock_close(fd);
        if (!out->ip)
            out->ip = first_interface_address();
    }
    return out->ip ? XNET_UDP_OK : XNET_UDP_ENETDOWN;
}

int xnet_udp_link_up(void)
{
    xnet_udp_addr a;

    return g.up && xnet_udp_local_addr(&a) == XNET_UDP_OK;
}

uint16_t xnet_udp_game_port(void)
{
    return (uint16_t)(XNET_UDP_GAME_PORT + g.port_offset);
}

/* ---- sockets ---- */
static int set_nonblocking(sock_t fd, int on)
{
#if defined(_WIN32)
    u_long v = on ? 1 : 0;

    return ioctlsocket(fd, FIONBIO, &v) == 0 ? 0 : last_error();
#else
    int flags = fcntl(fd, F_GETFL, 0);

    if (flags < 0)
        return last_error();
    flags = on ? (flags | O_NONBLOCK) : (flags & ~O_NONBLOCK);
    return fcntl(fd, F_SETFL, flags) == 0 ? 0 : last_error();
#endif
}

static int open_socket(int host_side, xnet_udp_socket **out)
{
    xnet_udp_socket *s;
    int one = 1;

    *out = NULL;
    if (!g.up)
        return XNET_UDP_ENOTREADY;
    s = (xnet_udp_socket *)calloc(1, sizeof *s);
    if (!s)
        return XNET_UDP_EINVAL;
    s->fd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s->fd == SOCK_NONE) {
        int e = last_error();

        free(s);
        return e;
    }
    s->host_side = host_side;
    setsockopt(s->fd, SOL_SOCKET, SO_BROADCAST, (const char *)&one, sizeof one);
    /* Copies on one PC only (a loopback net_interface, each with its own 127.x address): Wine binds the whole loopback
     * device when a program asks for one address of it, so a Windows copy and a Linux copy on the same port clash
     * unless both allow sharing. Each datagram still goes to the copy whose address it names. Never set in normal
     * play: there a second program on the port must fail, not listen in. */
    if (g.loopback)
        setsockopt(s->fd, SOL_SOCKET, SO_REUSEADDR, (const char *)&one, sizeof one);
    set_nonblocking(s->fd, 1);
    s->nonblocking = 1;
    *out = s;
    return XNET_UDP_OK;
}

int xnet_udp_vdp_header_ok(const void *data, size_t size)
{
    const uint8_t *d = (const uint8_t *)data;

    /* the game data's length, 2 bytes big-endian (network order; SDK patch 0025, the CoD4 capture 01 43 = 323),
     * can't claim more than follows it */
    return size >= 2 && (size_t)((d[0] << 8) | d[1]) <= size - 2;
}

int xnet_udp_vdp_le_header_ok(const void *data, size_t size)
{
    const uint8_t *d = (const uint8_t *)data;

    /* the original Xbox's: the same length in the x86 console's own order (Big Red One's connection request is
     * 0D 00 and 13 bytes, run mpl3, 2026-12-15) */
    return size >= 2 && (size_t)((d[1] << 8) | d[0]) <= size - 2;
}

static int vdp_ok(const xnet_udp_socket *s, const void *data, size_t size)
{
    return !s->vdp || (s->vdp == XNET_UDP_VDP_LE ? xnet_udp_vdp_le_header_ok : xnet_udp_vdp_header_ok)(data, size);
}

int xnet_udp_open(int kind, xnet_udp_socket **out)
{
    int e = open_socket(0, out);

    /* VDP is carried as plain UDP, but its length prefix is checked here, at the boundary every game shares, so a
     * game's VDP reader never sees a length longer than the datagram (MP-SECURITY row 16) */
    if (!e)
        (*out)->vdp = kind == XNET_UDP_VDP || kind == XNET_UDP_VDP_LE ? kind : 0;
    return e;
}

int xnet_udp_host_open(uint16_t port, xnet_udp_socket **out)
{
    int e = open_socket(1, out);
    struct sockaddr_in sa;
    xnet_udp_addr a;

    if (e)
        return e;
    a.ip = g.iface;
    a.port = port;
    to_sockaddr(&a, &sa);
    if (bind((*out)->fd, (struct sockaddr *)&sa, sizeof sa) != 0) {
        e = last_error();
        xnet_udp_close(*out);
        *out = NULL;
    } else {
        (*out)->bound = 1;
    }
    return e;
}

int xnet_udp_bind(xnet_udp_socket *s, uint16_t port)
{
    struct sockaddr_in sa;
    xnet_udp_addr a;

    a.ip = g.iface;     /* 0209: a bind to "any address" goes to net_interface */
    a.port = port ? wire_port((uint16_t)(port + g.port_offset)) : 0;
    to_sockaddr(&a, &sa);
    if (bind(s->fd, (struct sockaddr *)&sa, sizeof sa) != 0)
        return last_error();
    s->bound = 1;
    s->game_port = port;
    return XNET_UDP_OK;
}

int xnet_udp_set_broadcast(xnet_udp_socket *s, int on)
{
    int v = on ? 1 : 0;

    return setsockopt(s->fd, SOL_SOCKET, SO_BROADCAST, (const char *)&v, sizeof v) == 0 ? 0 : last_error();
}

int xnet_udp_set_nonblocking(xnet_udp_socket *s, int on)
{
    int e = set_nonblocking(s->fd, on);

    if (!e)
        s->nonblocking = on;
    return e;
}

static int send_one(xnet_udp_socket *s, const void *data, size_t size, const xnet_udp_addr *to)
{
    struct sockaddr_in sa;

    if (!s->bound && g.iface) {     /* a socket the game never bound still sends from net_interface, not from the
                                     * address the system would pick (on one PC that was 127.0.0.1) */
        xnet_udp_addr own = { g.iface, 0 };

        to_sockaddr(&own, &sa);
        if (bind(s->fd, (struct sockaddr *)&sa, sizeof sa) != 0)
            return last_error();
    }
    s->bound = 1;
    to_sockaddr(to, &sa);
    if (!s->host_side)
        sa.sin_port = htons(wire_port(to->port));
    if (sendto(s->fd, (const char *)data, (int)size, 0, (struct sockaddr *)&sa, sizeof sa) < 0)
        return last_error();
    lock_take(&g.lock);
    g.stats.sent++;
    lock_give(&g.lock);
    return XNET_UDP_OK;
}


/* ---- groups: members, HELLO, sealed frames (caller holds the lock for the member table) ---- */
static void group_pump(void);
static void group_flush(void);

/* by where its frames come from: its address, or a punched address still waiting for its first frame (*cand = 1) */
static struct group_member *member_by_addr(uint32_t ip, uint16_t port, int *cand)
{
    int i;

    if (cand)
        *cand = 0;
    for (i = 0; i < MOST_MEMBERS; i++) {
        struct group_member *m = &g.members[i];

        if (!m->used)
            continue;
        if (m->real.ip == ip && m->real.port == port && ip)
            return m;
        if (m->has_cand && m->cand.ip == ip && m->cand.port == port) {
            if (cand)
                *cand = 1;
            return m;
        }
    }
    return NULL;
}

/* by key: the key its session proved, or the key it is pinned to */
static struct group_member *member_by_key(const uint8_t key[XNET_CRYPTO_KEY])
{
    int i;

    for (i = 0; i < MOST_MEMBERS; i++) {
        struct group_member *m = &g.members[i];

        if (m->used && ((m->has_session && !memcmp(m->peer_key, key, XNET_CRYPTO_KEY)) ||
                        (m->pinned && !memcmp(m->expect_key, key, XNET_CRYPTO_KEY))))
            return m;
    }
    return NULL;
}

static struct group_member *member_by_channel(uint32_t channel)
{
    int i;

    for (i = 0; i < MOST_MEMBERS; i++)
        if (g.members[i].used && g.members[i].relay_bound && g.members[i].relay_channel == channel)
            return &g.members[i];
    return NULL;
}

static struct group_member *member_by_standin(uint32_t standin)
{
    int i;

    for (i = 0; i < MOST_MEMBERS; i++)
        if (g.members[i].used && g.members[i].standin == standin)
            return &g.members[i];
    return NULL;
}

static struct group_member *member_add(const xnet_udp_addr *real)
{
    int i, n;

    for (i = 0; i < MOST_MEMBERS; i++)
        if (!g.members[i].used) {
            struct group_member *m = &g.members[i];

            memset(m, 0, sizeof *m);
            m->used = 1;
            m->real = *real;
            /* 10.88.0.n with n = slot + 1, never 0 or 255 */
            n = i + 1;
            m->standin = htonl(XNET_UDP_STANDIN_NET | (uint32_t)n);
            xnet_crypto_salt(m->my_salt);
            m->last_heard_ms = m->joined_ms = now_ms();
            return m;
        }
    return NULL;
}

static int banned_key(const uint8_t key[XNET_CRYPTO_KEY])
{
    int i;

    for (i = 0; i < g.banned_count; i++)
        if (!memcmp(g.banned[i], key, XNET_CRYPTO_KEY))
            return 1;
    return 0;
}

static int raw_send(xnet_udp_socket *s, const void *data, size_t size, const xnet_udp_addr *to)
{
    struct sockaddr_in sa;

    to_sockaddr(to, &sa);
    if (sendto(s->fd, (const char *)data, (int)size, 0, (struct sockaddr *)&sa, sizeof sa) < 0)
        return last_error();
    g.stats.sent++;
    return XNET_UDP_OK;
}

/* How frames to a member go now: the relay while no direct frame has opened and a channel is open; otherwise its
 * address, from the MPLS host socket if it was punched, else from a game socket. Caller holds the lock. */
static int path_of(const struct group_member *m)
{
    if (m->relay_bound && !m->direct_ok)
        return XNET_UDP_PATH_RELAY;
    if (!m->real.ip)
        return XNET_UDP_PATH_NONE;
    return m->via_host ? XNET_UDP_PATH_PUNCHED : XNET_UDP_PATH_DIRECT;
}

/* s: the game socket the game used (NULL = the member's last one). A relay frame is queued and goes out after the
 * lock is released (group_flush), because the relay's own send comes back into xnet_udp_send. */
static int send_frame(xnet_udp_socket *s, struct group_member *m, const uint8_t *frame, size_t n)
{
    switch (path_of(m)) {
    case XNET_UDP_PATH_RELAY: {
        struct group_outbound *o;

        if (n > XNET_UDP_RELAY_MAX_FRAME)
            return XNET_UDP_EMSGSIZE;           /* never split: the game's packet is dropped instead */
        if (g.outq_count >= (int)(sizeof g.outq / sizeof g.outq[0]))
            return XNET_UDP_ENOBUFS;
        o = &g.outq[g.outq_count++];
        o->channel = m->relay_channel;
        o->len = (uint16_t)n;
        memcpy(o->frame, frame, n);
        g.stats.relayed++;
        return XNET_UDP_OK;
    }
    case XNET_UDP_PATH_PUNCHED:
        if (!g.host_sock)
            return XNET_UDP_ENETUNREACH;
        return raw_send(g.host_sock, frame, n, &m->real);
    case XNET_UDP_PATH_DIRECT:
        if (s && !s->host_side)
            m->sock = s;
        if (!m->sock)
            return XNET_UDP_ENETUNREACH;
        return raw_send(m->sock, frame, n, &m->real);
    default:
        return XNET_UDP_ENETUNREACH;
    }
}

static size_t hello_frame(int reply, const uint8_t *salt, uint8_t buf[XNET_HELLO_SIZE])
{
    xnet_hello h;

    memset(&h, 0, sizeof h);
    memcpy(h.public_key, g.me.public_key, XNET_CRYPTO_KEY);
    memcpy(h.salt, salt, XNET_CRYPTO_SALT);
    memcpy(h.build, g.build, sizeof h.build);
    h.reply = (uint8_t)(reply ? 1 : 0);
    return xnet_hello_encode(&h, buf, XNET_HELLO_SIZE);
}

static void send_hello_salt(xnet_udp_socket *s, struct group_member *m, int reply, const uint8_t *salt)
{
    uint8_t buf[XNET_HELLO_SIZE];
    size_t n = hello_frame(reply, salt, buf);

    if (n && send_frame(s, m, buf, n) == XNET_UDP_OK)
        m->last_hello_ms = now_ms();
}

static void send_hello(xnet_udp_socket *s, struct group_member *m, int reply)
{
    send_hello_salt(s, m, reply, m->my_salt);
}

static int send_sealed(xnet_udp_socket *s, struct group_member *m, int type, uint16_t dst_port, uint16_t src_port,
                       const void *data, size_t size)
{
    uint8_t inner[XNET_CRYPTO_MAX_PAYLOAD], frame[XNET_CRYPTO_MAX_PACKET];
    size_t n;

    if (size > XNET_CRYPTO_MAX_PAYLOAD - GROUP_INNER)
        return XNET_UDP_EMSGSIZE;
    if (path_of(m) == XNET_UDP_PATH_RELAY && size > XNET_UDP_RELAY_MAX_DATA)
        return XNET_UDP_EMSGSIZE;
    inner[0] = (uint8_t)dst_port;
    inner[1] = (uint8_t)(dst_port >> 8);
    inner[2] = (uint8_t)src_port;
    inner[3] = (uint8_t)(src_port >> 8);
    if (size)
        memcpy(inner + GROUP_INNER, data, size);
    n = xnet_crypto_seal(&m->session, type, inner, GROUP_INNER + size, frame, sizeof frame);
    if (!n)
        return XNET_UDP_EMSGSIZE;
    m->last_sent_ms = now_ms();
    return send_frame(s, m, frame, n);
}

/* A HELLO answer goes back where the HELLO came from: a punched address not proven yet, or the member's path */
static void hello_answer(xnet_udp_socket *s, struct group_member *m, int cand, const uint8_t *salt)
{
    if (cand && g.host_sock) {
        uint8_t buf[XNET_HELLO_SIZE];
        size_t n = hello_frame(1, salt, buf);

        if (n && raw_send(g.host_sock, buf, n, &m->cand) == XNET_UDP_OK)
            m->last_hello_ms = now_ms();
    } else
        send_hello_salt(s, m, 1, salt);
}

/* A member nothing has proved yet (no frame of its opened) starts over at a new address, pinned to the key the
 * service vouched for; its unproven session is dropped. The stand-in and a bound relay channel stay. */
static void member_restart(struct group_member *m, const xnet_udp_addr *real, const uint8_t key[XNET_CRYPTO_KEY])
{
    uint32_t standin = m->standin, channel = m->relay_channel;
    int bound = m->relay_bound;

    memset(m, 0, sizeof *m);
    m->used = 1;
    m->real = *real;
    m->standin = standin;
    m->relay_bound = bound;
    m->relay_channel = channel;
    m->pinned = 1;
    memcpy(m->expect_key, key, XNET_CRYPTO_KEY);
    xnet_crypto_salt(m->my_salt);
    m->last_heard_ms = m->joined_ms = now_ms();
}

/* A keep-alive to a punched address that isn't proven yet: the answer's frame proves it (group_packet). */
static void send_to_cand(struct group_member *m)
{
    uint8_t frame[XNET_CRYPTO_MAX_PACKET];
    size_t n;

    if (!g.host_sock || !m->has_session)
        return;
    n = xnet_crypto_seal(&m->session, XNET_CRYPTO_KEEPALIVE, NULL, 0, frame, sizeof frame);
    if (n)
        raw_send(g.host_sock, frame, n, &m->cand);
}

/* DATA that opened off a game socket (host socket, relay) waits here for the game socket of its port */
static void inbound_put(uint16_t dst, const xnet_udp_addr *from, const void *data, size_t len)
{
    struct group_inbound *q;

    if (g.inq_count >= (int)(sizeof g.inq / sizeof g.inq[0]) || len > sizeof q->data) {
        g.stats.dropped_size++;     /* the game isn't reading: dropped, as a full socket buffer would */
        return;
    }
    q = &g.inq[g.inq_count++];
    q->dst = dst;
    q->from = *from;
    q->len = (uint16_t)len;
    memcpy(q->data, data, len);
}

/* A datagram that came in on a game socket from a member, or a HELLO while hosting. Returns the payload size it put
 * in out (>= 0, `from` set to the member's stand-in), or -1 when the packet was the layer's own or was refused (the
 * caller reads the next one). Caller holds the lock. Every refusal is counted; nothing refused reaches the game. */
static int group_packet(xnet_udp_socket *s, int path, struct group_member *m, const uint8_t *pkt, size_t n,
                        uint32_t ip, uint16_t port, void *out, size_t out_size, xnet_udp_addr *from, uint16_t *dst_out)
{
    uint8_t body[XNET_CRYPTO_MAX_PACKET];
    int type = 0, got, cand = 0, first;

    if (path != PATH_RELAY)     /* a relay's frames are keyed by channel (m given), never by the relay's address */
        m = member_by_addr(ip, port, &cand);

    if (n == XNET_HELLO_SIZE && pkt[4] == XNET_CRYPTO_HELLO) {
        xnet_hello h;
        xnet_udp_addr real = {ip, port};

        if (!xnet_hello_decode(pkt, n, &h) || banned_key(h.public_key) ||
            !memcmp(h.public_key, g.me.public_key, XNET_CRYPTO_KEY)) {
            g.stats.dropped_auth++;
            return -1;
        }
        if (strcmp(h.build, g.build) != 0) {     /* another build: refused before play */
            g.stats.dropped_auth++;
            return -1;
        }
        if (!m) {
            if (h.reply || !g.group_hosting || path == PATH_RELAY || !(m = member_add(&real))) {
                g.stats.dropped_auth++;     /* an answer nobody asked for, or not hosting, or the table is full */
                return -1;
            }
            m->via_host = path == PATH_HOST;
        }
        if (m->pinned && memcmp(h.public_key, m->expect_key, XNET_CRYPTO_KEY) != 0) {
            g.stats.dropped_auth++;         /* not the key this member was joined by: refused, no fallback */
            return -1;
        }
        if (m->has_session) {
            if (memcmp(m->peer_key, h.public_key, XNET_CRYPTO_KEY) != 0 || h.reply) {
                g.stats.dropped_auth++;     /* another key at a member's address, or a second answer: refused */
                return -1;
            }
            if (!memcmp(m->peer_salt, h.salt, XNET_CRYPTO_SALT)) {
                hello_answer(s, m, cand, m->my_salt);   /* a resend of the HELLO we have: answer, change nothing */
                return -1;
            }
            /* the member restarted (or someone replays an old HELLO): a pending session from a fresh salt */
            xnet_crypto_salt(m->pending_my_salt);
            if (xnet_crypto_session_start(&m->pending, &g.me, h.public_key, m->pending_my_salt, h.salt) != 0) {
                g.stats.dropped_auth++;
                return -1;
            }
            memcpy(m->pending_peer_salt, h.salt, XNET_CRYPTO_SALT);
            m->has_pending = 1;
            hello_answer(s, m, cand, m->pending_my_salt);
            return -1;
        }
        if (xnet_crypto_session_start(&m->session, &g.me, h.public_key, m->my_salt, h.salt) != 0) {
            g.stats.dropped_auth++;
            return -1;
        }
        memcpy(m->peer_key, h.public_key, XNET_CRYPTO_KEY);
        memcpy(m->peer_salt, h.salt, XNET_CRYPTO_SALT);
        m->has_session = 1;
        m->last_heard_ms = now_ms();
        if (!h.reply)
            send_hello(s, m, 1);
        else
            send_sealed(s, m, XNET_CRYPTO_KEEPALIVE, 0, 0, NULL, 0);   /* proves our key to the host at once */
        return -1;
    }
    if (!m || !m->has_session) {
        g.stats.dropped_auth++;
        return -1;
    }
    got = xnet_crypto_open(&m->session, pkt, n, &type, body, sizeof body);
    if (got < 0 && m->has_pending) {
        int got2 = xnet_crypto_open(&m->pending, pkt, n, &type, body, sizeof body);

        if (got2 >= 0) {                     /* the member really restarted: its new session takes over */
            m->session = m->pending;
            memcpy(m->my_salt, m->pending_my_salt, XNET_CRYPTO_SALT);
            memcpy(m->peer_salt, m->pending_peer_salt, XNET_CRYPTO_SALT);
            m->has_pending = 0;
            got = got2;
        }
    }
    if (got < 0) {
        if (got == XNET_CRYPTO_REPLAY)
            g.stats.dropped_replay++;
        else
            g.stats.dropped_auth++;
        return -1;
    }
    m->last_heard_ms = now_ms();
    first = !m->confirmed;
    m->confirmed = 1;
    if (path == PATH_GAME) {
        m->sock = s;
        m->direct_ok = 1;
    } else if (path == PATH_HOST) {
        if (cand) {                          /* the punched address is proven: it replaces the old one */
            m->real = m->cand;
            m->has_cand = 0;
        }
        m->via_host = 1;
        m->direct_ok = 1;
    }
    if (type == XNET_CRYPTO_BYE) {
        memset(m, 0, sizeof *m);
        return -1;
    }
    if (first)                               /* answer at once, so the other side is confirmed too */
        send_sealed(path == PATH_GAME ? s : NULL, m, XNET_CRYPTO_KEEPALIVE, 0, 0, NULL, 0);
    if (type != XNET_CRYPTO_DATA)
        return -1;                           /* keep-alive / punch: the layer's own */
    if ((size_t)got < GROUP_INNER) {
        g.stats.dropped_auth++;
        return -1;
    }
    {
        uint16_t dst = (uint16_t)(body[0] | body[1] << 8), src = (uint16_t)(body[2] | body[3] << 8);
        size_t len = (size_t)got - GROUP_INNER;

        if (path == PATH_GAME && s->game_port && dst != s->game_port) {   /* for another of the game's ports */
            g.stats.dropped_auth++;
            return -1;
        }
        if (len > out_size) {
            g.stats.dropped_size++;
            return -1;
        }
        memcpy(out, body + GROUP_INNER, len);
        from->ip = m->standin;
        from->port = src;
        if (dst_out)
            *dst_out = dst;
        g.stats.received++;
        return (int)len;
    }
}

int xnet_udp_send(xnet_udp_socket *s, const void *data, size_t size, const xnet_udp_addr *to)
{
    int i, e = XNET_UDP_OK, any = 0;

    if (!vdp_ok(s, data, size))
        return XNET_UDP_EINVAL;         /* as patch 0025: a bad header is never sent */

    if (to->ip == 0xFFFFFFFFu) {
        /* the LAN broadcast (skipped on a loopback interface), then each named peer as unicast (0209) */
        if (!g.loopback) {
            e = send_one(s, data, size, to);
            any = !e;
        }
        for (i = 0; i < g.peer_count; i++) {
            xnet_udp_addr p = g.peers[i];

            if (!p.port)
                p.port = to->port;
            if (!send_one(s, data, size, &p))
                any = 1;
        }
        /* and to every group member, sealed (the broadcast goes to the group: 4.7) */
        lock_take(&g.lock);
        for (i = 0; g.group_on && i < MOST_MEMBERS; i++)
            if (g.members[i].used && g.members[i].has_session &&
                send_sealed(s, &g.members[i], XNET_CRYPTO_DATA, to->port, s->game_port, data, size) == XNET_UDP_OK)
                any = 1;
        lock_give(&g.lock);
        group_flush();
        return any ? XNET_UDP_OK : (e ? e : XNET_UDP_ENETUNREACH);
    }
    if (is_standin(to->ip)) {
        struct group_member *m;

        lock_take(&g.lock);
        m = g.group_on ? member_by_standin(to->ip) : NULL;
        if (!m)
            e = XNET_UDP_EHOSTUNREACH;
        else if (!m->has_session) {
            /* not met yet: say HELLO from this socket (its NAT mapping is the one that counts) and drop this
             * datagram; the game's own connection packets are sent again */
            if (now_ms() - m->last_hello_ms >= GROUP_HELLO_GAP_MS)
                send_hello(s, m, 0);
            e = XNET_UDP_OK;
        } else
            e = send_sealed(s, m, XNET_CRYPTO_DATA, to->port, s->game_port, data, size);
        lock_give(&g.lock);
        group_flush();
        return e;
    }
    lock_take(&g.lock);
    i = s->host_side || allowed(to->ip);
    lock_give(&g.lock);
    if (!i)
        return XNET_UDP_EHOSTUNREACH;   /* as 0211: a refused destination closes just that connection */
    return send_one(s, data, size, to);
}

static int wait_readable(sock_t fd, int timeout_ms)
{
    fd_set set;
    struct timeval tv;

    FD_ZERO(&set);
    FD_SET(fd, &set);
    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;
    return select((int)fd + 1, &set, NULL, NULL, &tv) > 0;
}

int xnet_udp_recv(xnet_udp_socket *s, void *data, size_t size, xnet_udp_addr *from, int timeout_ms)
{
    uint64_t deadline = timeout_ms > 0 ? now_ms() + (uint64_t)timeout_ms : 0;
    /* A sealed group frame (at most XNET_CRYPTO_MAX_PACKET) may be bigger than the payload buffer the game gave: it
     * lands in `small` then, and opens to a payload that must fit. Otherwise the game's own buffer is used. */
    uint8_t small[XNET_CRYPTO_MAX_PACKET];
    uint8_t *in = size >= sizeof small ? (uint8_t *)data : small;
    size_t cap = size >= sizeof small ? size : sizeof small;

    for (;;) {
        struct sockaddr_in sa;
        socklen_t len = sizeof sa;
        int n, ok, queued = -1, i;

        /* group DATA that opened off this socket (MPLS host socket, relay) and is for this socket's port */
        lock_take(&g.lock);
        for (i = 0; i < g.inq_count && queued < 0; i++)
            if (!s->host_side && (!s->game_port || g.inq[i].dst == s->game_port))
                queued = i;
        if (queued >= 0) {
            struct group_inbound *q = &g.inq[queued];

            n = q->len;
            if ((size_t)n > size || (!vdp_ok(s, q->data, (size_t)n))) {
                g.stats.dropped_size++;
                n = -1;
            } else {
                memcpy(data, q->data, (size_t)n);
                if (from)
                    *from = q->from;
            }
            g.inq_count--;
            memmove(q, q + 1, (size_t)(g.inq_count - queued) * sizeof *q);
            lock_give(&g.lock);
            if (n < 0)
                continue;
            return n;
        }
        ok = g.have_tr;
        lock_give(&g.lock);

        if (timeout_ms > 0) {
            uint64_t now = now_ms();
            int slice;

            if (now >= deadline)
                return -XNET_UDP_EWOULDBLOCK;
            slice = (int)(deadline - now);
            if (ok && slice > 5)
                slice = 5;      /* with MPLS on, frames also come in through the queue: look at it every 5 ms */
            if (!wait_readable(s->fd, slice))
                continue;
        } else if (timeout_ms == 0 && !s->nonblocking && !wait_readable(s->fd, 0)) {
            return -XNET_UDP_EWOULDBLOCK;
        }
#if defined(_WIN32)
        n = (int)recvfrom(s->fd, (char *)in, (int)cap, 0, (struct sockaddr *)&sa, &len);
        if (n < 0) {
            int e = last_error();

            if (e == WSAECONNRESET)     /* Windows reports an earlier send's ICMP "port unreachable" here: skip it */
                continue;
            if (e == WSAEMSGSIZE) {     /* bigger than the buffer: Windows hands over the cut piece; drop it whole */
                lock_take(&g.lock);
                g.stats.dropped_size++;
                lock_give(&g.lock);
                continue;
            }
            return -e;
        }
#else
        /* MSG_TRUNC: the datagram's real size, so one too big for the buffer is seen and dropped whole */
        n = (int)recvfrom(s->fd, (char *)in, cap, MSG_TRUNC, (struct sockaddr *)&sa, &len);
        if (n < 0)
            return -last_error();
        if ((size_t)n > cap) {
            lock_take(&g.lock);
            g.stats.dropped_size++;
            lock_give(&g.lock);
            continue;
        }
#endif
        if (len < (socklen_t)sizeof sa || sa.sin_family != AF_INET)
            continue;           /* not an IPv4 sender: never ours */
        lock_take(&g.lock);
        if (!flood_allow(s, sa.sin_addr.s_addr, sa.sin_port, now_ms(),
                         s->host_side && n >= 3 && !memcmp(in, "XNG", 3) &&
                             member_by_addr(sa.sin_addr.s_addr, ntohs(sa.sin_port), NULL) != NULL)) {
            g.stats.dropped_flood++;
            lock_give(&g.lock);
            continue;           /* dropped before anything parses it */
        }
        /* group traffic on a game socket: a member's frames, or a HELLO while hosting. A member may be anywhere on
         * the internet, so this comes before the LAN filter; only frames that open under its key get through. */
        if (!s->host_side && n >= 3 && !memcmp(in, "XNG", 3)) {
            xnet_udp_addr who;

            /* "XNG" is the layer's own frame: never handed to the game. Without a group, or from an address that
             * isn't a member (and isn't a HELLO while hosting), it is refused here. */
            if (!g.group_on || !(member_by_addr(sa.sin_addr.s_addr, ntohs(sa.sin_port), NULL) ||
                                 (g.group_hosting && n == XNET_HELLO_SIZE))) {
                g.stats.dropped_auth++;
                lock_give(&g.lock);
                continue;
            }

            n = group_packet(s, PATH_GAME, NULL, in, (size_t)n, sa.sin_addr.s_addr, ntohs(sa.sin_port), data, size,
                             &who, NULL);
            if (n >= 0 && !vdp_ok(s, data, (size_t)n)) {
                g.stats.dropped_size++;
                n = -1;
            }
            lock_give(&g.lock);
            if (n < 0)
                continue;
            if (from)
                *from = who;
            return n;
        }
        ok = s->host_side || allowed(sa.sin_addr.s_addr);
        if (!ok)
            g.stats.dropped_filter++;
        else if ((size_t)n > size) {
            ok = 0;
            g.stats.dropped_size++;     /* bigger than the caller's buffer: dropped whole, never cut short */
        } else if (!vdp_ok(s, in, (size_t)n)) {
            ok = 0;
            g.stats.dropped_size++;     /* a VDP length past the datagram: dropped whole (row 16) */
        } else
            g.stats.received++;
        lock_give(&g.lock);
        if (!ok)
            continue;           /* dropped before anything parses it (0211, size) */
        if (in != (uint8_t *)data)
            memcpy(data, in, (size_t)n);
        if (from) {
            from->ip = sa.sin_addr.s_addr;
            from->port = s->host_side ? ntohs(sa.sin_port) : game_port_of(ntohs(sa.sin_port));
        }
        return n;
    }
}

void xnet_udp_close(xnet_udp_socket *s)
{
    int i;

    if (!s)
        return;
    if (g.up) {
        lock_take(&g.lock);
        for (i = 0; i < MOST_MEMBERS; i++)
            if (g.members[i].sock == s)
                g.members[i].sock = NULL;
        if (g.host_sock == s)
            g.host_sock = NULL;
        lock_give(&g.lock);
    }
    sock_close(s->fd);
    free(s);
}

/* ---- XNet connect calls: on a LAN they just work (0025) ---- */
int xnet_udp_connect(const xnet_udp_addr *peer)
{
    int ok;

    if (!is_standin(peer->ip))
        return XNET_UDP_OK;
    lock_take(&g.lock);
    ok = g.group_on && member_by_standin(peer->ip) != NULL;
    lock_give(&g.lock);
    return ok ? XNET_UDP_OK : XNET_UDP_EHOSTUNREACH;
}

int xnet_udp_connect_status(const xnet_udp_addr *peer)
{
    struct group_member *m;
    int st;

    if (!is_standin(peer->ip))
        return XNET_UDP_CONN_CONNECTED;
    lock_take(&g.lock);
    m = g.group_on ? member_by_standin(peer->ip) : NULL;
    /* connected only once a sealed frame from it opened: a HELLO alone proves nothing (it carries no secret) */
    st = !m ? XNET_UDP_CONN_LOST : m->confirmed ? XNET_UDP_CONN_CONNECTED : XNET_UDP_CONN_PENDING;
    lock_give(&g.lock);
    return st;
}

int xnet_udp_admit(const xnet_udp_addr *peer, int seconds)
{
    uint64_t until = seconds > 0 ? now_ms() + (uint64_t)seconds * 1000u : 0;
    int i, e = XNET_UDP_OK;

    lock_take(&g.lock);
    for (i = 0; i < g.admit_count && g.admits[i].ip != peer->ip; i++)
        ;
    if (i == g.admit_count) {
        if (g.admit_count < MOST_ADMITS)
            g.admit_count++;
        else
            for (i = 0; i < MOST_ADMITS - 1 && g.admits[i].until_ms && g.admits[i].until_ms > now_ms(); i++)
                ;   /* full: reuse an expired slot, else the last one */
    }
    g.admits[i].ip = peer->ip;
    g.admits[i].until_ms = until;
    lock_give(&g.lock);
    return e;
}

/* ---- the LAN list ---- */
static void upsert_server(const xnet_udp_server *in)
{
    xnet_udp_server copy = *in, *slot = NULL;
    int i, oldest = 0, same_ip = 0, oldest_same_ip = -1;

    addr_text(&copy.addr, copy.addr_text, sizeof copy.addr_text);
    copy.seen_ms = now_ms();
    lock_take(&g.lock);
    for (i = 0; i < g.server_count; i++) {
        if (g.servers[i].addr.ip == copy.addr.ip && g.servers[i].addr.port == copy.addr.port)
            slot = &g.servers[i];
        if (g.servers[i].addr.ip == copy.addr.ip) {
            same_ip++;
            if (oldest_same_ip < 0 || g.servers[i].seen_ms < g.servers[oldest_same_ip].seen_ms)
                oldest_same_ip = i;
        }
        if (g.servers[i].seen_ms < g.servers[oldest].seen_ms)
            oldest = i;
    }
    /* One address gets at most XNET_UDP_LIST_PER_ADDRESS rows; a new port from an address at its cap replaces that
     * address's own oldest row, so spamming ports from one host can never push other hosts' rows out. */
    if (!slot && same_ip >= XNET_UDP_LIST_PER_ADDRESS)
        slot = &g.servers[oldest_same_ip];
    if (!slot)
        slot = g.server_count < MOST_SERVERS ? &g.servers[g.server_count++] : &g.servers[oldest];
    if (copy.ping_ms < 0 && slot->addr.ip == copy.addr.ip)
        copy.ping_ms = slot->ping_ms;   /* keep a measured ping until a new one comes */
    *slot = copy;
    lock_give(&g.lock);
    if (g.on_entry)
        g.on_entry(&copy, g.on_entry_user);
}

void xnet_udp_lan_report(const xnet_udp_server *server)
{
    upsert_server(server);
}

int xnet_udp_lan_list(xnet_udp_server *out, int most)
{
    uint64_t now = now_ms();
    int i, n = 0, kept = 0;

    lock_take(&g.lock);
    for (i = 0; i < g.server_count; i++)
        if (now - g.servers[i].seen_ms < LAN_TTL_MS)
            g.servers[kept++] = g.servers[i];
    g.server_count = kept;
    /* newest first */
    for (i = g.server_count - 1; i >= 0 && n < most; i--)
        out[n++] = g.servers[i];
    lock_give(&g.lock);
    return n;
}

void xnet_udp_set_refresh_hook(void (*query)(void))
{
    g.refresh_hook = query;
}

void xnet_udp_lan_set_callback(void (*on_entry)(const xnet_udp_server *entry, void *user), void *user)
{
    g.on_entry = on_entry;
    g.on_entry_user = user;
}

/* ---- the PC-style query (CODL): asking ---- */
static void send_query(void)
{
    xnet_udp_lan_query q;
    uint8_t buf[XNET_UDP_LAN_MAX_DATAGRAM];
    xnet_udp_addr to = {0xFFFFFFFFu, XNET_UDP_LAN_QUERY_PORT};
    size_t n;

    memset(&q, 0, sizeof q);
    g.query_nonce = (uint32_t)(xnative_monotonic_100ns() * 2654435761u) ^ 0x5A5A1234u;
    q.nonce = g.query_nonce;
    memcpy(q.game, g.query_game, sizeof q.game);
    n = xnet_udp_lan_encode_query(&q, buf, sizeof buf);
    g.query_sent_ms = now_ms();
    if (n)
        xnet_udp_send(g.query_sock, buf, n, &to);
    if (g.refresh_hook)
        g.refresh_hook();       /* the game's own system-link query too */
}

void xnet_udp_lan_start_query(const char *game)
{
    if (!g.up)
        return;
    if (!g.query_sock && xnet_udp_host_open(0, &g.query_sock) != XNET_UDP_OK)
        return;
    snprintf(g.query_game, sizeof g.query_game, "%s", game ? game : "");
    g.querying = 1;
    send_query();
}

void xnet_udp_lan_cancel(void)
{
    g.querying = 0;
    xnet_udp_close(g.query_sock);
    g.query_sock = NULL;
}

/* ---- answering, while this copy hosts ---- */
void xnet_udp_lan_set_host_info(const xnet_udp_lan_info *info)
{
    if (!info) {
        g.hosting = 0;
        xnet_udp_close(g.answer_sock);
        g.answer_sock = NULL;
        return;
    }
    g.host_info = *info;
    if (!g.host_info.port)
        g.host_info.port = xnet_udp_game_port();
    if (!g.answer_sock && g.up && xnet_udp_host_open(XNET_UDP_LAN_QUERY_PORT, &g.answer_sock) != XNET_UDP_OK)
        fprintf(stderr, "[xnet] can't answer LAN queries: UDP %u is taken\n", XNET_UDP_LAN_QUERY_PORT);
    g.hosting = 1;
}

void xnet_udp_pump(void)
{
    uint8_t buf[XNET_UDP_LAN_MAX_DATAGRAM + 1];
    xnet_udp_addr from;
    int n;

    if (!g.up)
        return;
    group_pump();
    while (g.hosting && g.answer_sock &&
           (n = xnet_udp_recv(g.answer_sock, buf, sizeof buf, &from, 0)) >= 0) {
        xnet_udp_lan_query q;
        char who[24];
        size_t out;
        int ok;

        lock_take(&g.lock);
        ok = allowed(from.ip);
        lock_give(&g.lock);
        if (!ok || !xnet_udp_lan_decode_query(buf, (size_t)n, &q) || strcmp(q.game, g.host_info.game) != 0)
            continue;
        addr_text(&from, who, sizeof who);
        who[strcspn(who, ":")] = '\0';  /* the limit is per address */
        if (!xnet_udp_reply_limit_allow(&g.reply_limit, who, now_ms()))
            continue;
        g.host_info.nonce = q.nonce;
        out = xnet_udp_lan_encode_info(&g.host_info, buf, sizeof buf);
        if (out)
            xnet_udp_send(g.answer_sock, buf, out, &from);
    }
    if (!g.querying || !g.query_sock)
        return;
    while ((n = xnet_udp_recv(g.query_sock, buf, sizeof buf, &from, 0)) >= 0) {
        xnet_udp_lan_info info;
        xnet_udp_server s;
        int ok;

        lock_take(&g.lock);
        ok = allowed(from.ip);
        lock_give(&g.lock);
        if (!ok || !xnet_udp_lan_decode_info(buf, (size_t)n, &info) || info.nonce != g.query_nonce)
            continue;
        memset(&s, 0, sizeof s);
        s.addr.ip = from.ip;            /* from the socket, never from the packet */
        s.addr.port = info.port;
        snprintf(s.game, sizeof s.game, "%s", info.game);
        snprintf(s.name, sizeof s.name, "%s", info.name);
        snprintf(s.map, sizeof s.map, "%s", info.map);
        snprintf(s.mode, sizeof s.mode, "%s", info.mode);
        s.players = info.players;
        s.max_players = info.max_players;
        s.password = info.password;
        s.protocol = info.protocol;
        s.lan = 1;
        s.ping_ms = (int)(now_ms() - g.query_sent_ms);
        upsert_server(&s);
    }
    if (now_ms() - g.query_sent_ms >= REQUERY_MS)
        send_query();
}

/* ---- join ---- */
void xnet_udp_set_add_host_hook(int (*add_host)(const xnet_udp_addr *host, void *user), void *user)
{
    g.add_host = add_host;
    g.add_host_user = user;
}

int xnet_udp_join(const char *address, const char *password)
{
    xnet_udp_addr a;

    (void)password;     /* the game asks for it itself on joining */
    g.join_state = XNET_UDP_JOIN_CONNECTING;
    g.join_reason = XNET_UDP_REFUSED_NONE;
    if (!g.up || !address || !parse_host_port(address, &a)) {
        g.join_state = XNET_UDP_JOIN_REFUSED;
        g.join_reason = XNET_UDP_REFUSED_UNREACHABLE;
        return XNET_UDP_EINVAL;
    }
    if (!a.port)
        a.port = XNET_UDP_GAME_PORT;
    xnet_udp_admit(&a, 0);      /* the host gets in under net_lan_only, as a named peer would */
    if (g.add_host && g.add_host(&a, g.add_host_user) == 0) {
        g.join_state = XNET_UDP_JOIN_DIRECT;
        return XNET_UDP_OK;
    }
    g.join_state = XNET_UDP_JOIN_REFUSED;
    g.join_reason = XNET_UDP_REFUSED_UNREACHABLE;
    return XNET_UDP_EHOSTUNREACH;
}

int xnet_udp_join_status(int *refused_reason)
{
    int reason = g.join_reason;

    if (reason < XNET_UDP_REFUSED_NONE || reason > XNET_UDP_REFUSED_UNREACHABLE)
        reason = XNET_UDP_REFUSED_UNREACHABLE;      /* never anything the browser can't name */
    if (refused_reason)
        *refused_reason = reason;
    return g.join_state;
}

const char *xnet_udp_refused_text(int refused_reason)
{
    switch (refused_reason) {
    case XNET_UDP_REFUSED_NONE: return "";
    case XNET_UDP_REFUSED_PASSWORD: return "wrong password";
    case XNET_UDP_REFUSED_FULL: return "server full";
    case XNET_UDP_REFUSED_VERSION: return "different game version";
    case XNET_UDP_REFUSED_BANNED: return "banned from this server";
    case XNET_UDP_REFUSED_TIMEOUT: return "no answer";
    case XNET_UDP_REFUSED_UNREACHABLE: return "can't reach the server";
    default: return "refused";
    }
}

void xnet_udp_join_cancel(void)
{
    g.join_state = XNET_UDP_JOIN_IDLE;
    g.join_reason = XNET_UDP_REFUSED_NONE;
}

/* ---- groups ---- */
static int identity_ready(void);
static int group_start(void)
{
    if (!g.up)
        return XNET_UDP_ENOTREADY;
    if (identity_ready() != XNET_UDP_OK)
        return XNET_UDP_ENOTREADY;         /* no key folder: no internet groups (xnet_udp_config.key_dir) */
    g.group_on = 1;
    return XNET_UDP_OK;
}

/* "XNG1-" + 64 hex [+ "@host:port"]. Strict: anything else is refused. */
static int parse_invite(const char *text, uint8_t key[XNET_CRYPTO_KEY], xnet_udp_addr *addr, int *has_addr)
{
    size_t i;

    *has_addr = 0;
    if (strncmp(text, "XNG1-", 5) != 0)
        return XNET_UDP_EINVAL;
    text += 5;
    for (i = 0; i < 2 * XNET_CRYPTO_KEY; i++) {
        int c = text[i], v;

        if (c >= '0' && c <= '9')
            v = c - '0';
        else if (c >= 'a' && c <= 'f')
            v = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F')
            v = c - 'A' + 10;
        else
            return XNET_UDP_EINVAL;
        if (i & 1)
            key[i / 2] = (uint8_t)(key[i / 2] | v);
        else
            key[i / 2] = (uint8_t)(v << 4);
    }
    text += 2 * XNET_CRYPTO_KEY;
    if (!*text)
        return XNET_UDP_OK;
    if (*text != '@' || strlen(text + 1) > 255)
        return XNET_UDP_EINVAL;
    if (xnet_udp_resolve(text + 1, addr) != XNET_UDP_OK)
        return XNET_UDP_EINVAL;
    if (!addr->port)
        addr->port = XNET_UDP_GAME_PORT;
    *has_addr = 1;
    return XNET_UDP_OK;
}

static int identity_ready(void)
{
    if (!g.have_identity) {
        if (!g.key_dir[0] || xnet_crypto_identity_load(g.key_dir, &g.me) != 0)
            return XNET_UDP_ENOTREADY;
        g.have_identity = 1;
    }
    return XNET_UDP_OK;
}

int xnet_udp_group_join(const xnet_udp_group_config *config)
{
    xnet_udp_addr real = {0, 0};
    struct group_member *m;
    int e;

    if (!g.up)
        return XNET_UDP_ENOTREADY;
    if (!config)
        return XNET_UDP_ENOTREADY;
    if (config->invite_code) {
        uint8_t key[XNET_CRYPTO_KEY];
        int has_addr;

        if ((e = parse_invite(config->invite_code, key, &real, &has_addr)) != XNET_UDP_OK)
            return e;
        if (config->relay) {                /* relay only: our address is never sent to the host's */
            real.ip = 0;
            real.port = 0;
            has_addr = 0;
        }
        lock_take(&g.lock);
        if (!has_addr && !g.have_tr)
            e = XNET_UDP_ENOTREADY;         /* no address: only the list service can find the host */
        else
            e = group_start();
        if (!e && (banned_key(key) || !memcmp(key, g.me.public_key, XNET_CRYPTO_KEY)))
            e = XNET_UDP_EINVAL;
        if (!e) {
            m = member_by_key(key);
            if (!m && !(m = member_add(&real)))
                e = XNET_UDP_ENOBUFS;
            if (!e) {
                m->pinned = 1;
                memcpy(m->expect_key, key, XNET_CRYPTO_KEY);
                if (g.have_tr && (!has_addr || config->relay)) {
                    m->want_reach = config->relay ? 2 : 1;
                    m->asked_relay = config->relay != 0;
                }
            }
        }
        lock_give(&g.lock);
        group_flush();
        return e;
    }
    if (!config->direct || config->relay)
        return XNET_UDP_ENOTREADY;          /* the relay needs the host's key: an invite or a listing */
    if ((e = xnet_udp_resolve(config->direct, &real)) != XNET_UDP_OK)
        return e;
    if (!real.port)
        real.port = XNET_UDP_GAME_PORT;
    lock_take(&g.lock);
    e = group_start();
    if (!e) {
        m = member_by_addr(real.ip, real.port, NULL);
        if (!m && !(m = member_add(&real)))
            e = XNET_UDP_ENOBUFS;
    }
    lock_give(&g.lock);
    return e;
}

int xnet_udp_group_host(const char *meet_server, char *invite_out, size_t invite_size)
{
    int e, i;

    if (invite_out && invite_size)
        invite_out[0] = '\0';
    if (!g.up)
        return XNET_UDP_ENOTREADY;
    lock_take(&g.lock);
    if (meet_server && *meet_server && !g.have_tr)
        e = XNET_UDP_ENOTREADY;             /* listed hosting runs through the MPLS glue (set_transport) */
    else
        e = group_start();
    if (!e) {
        g.group_hosting = 1;                /* players who know this address or key can say HELLO */
        if (invite_out && invite_size >= XNET_UDP_INVITE_SIZE) {
            static const char hex[] = "0123456789abcdef";

            memcpy(invite_out, "XNG1-", 5);
            for (i = 0; i < (int)XNET_CRYPTO_KEY; i++) {
                invite_out[5 + 2 * i] = hex[g.me.public_key[i] >> 4];
                invite_out[6 + 2 * i] = hex[g.me.public_key[i] & 15];
            }
            invite_out[5 + 2 * XNET_CRYPTO_KEY] = '\0';
        }
    }
    lock_give(&g.lock);
    return e;
}

void xnet_udp_group_leave(void)
{
    int i;

    if (!g.up)
        return;
    lock_take(&g.lock);
    for (i = 0; i < MOST_MEMBERS; i++) {
        struct group_member *m = &g.members[i];

        if (m->used && m->has_session)
            send_sealed(NULL, m, XNET_CRYPTO_BYE, 0, 0, NULL, 0);
        memset(m, 0, sizeof *m);
    }
    g.group_on = 0;
    g.group_hosting = 0;
    g.inq_count = 0;
    lock_give(&g.lock);
    group_flush();                          /* a relayed BYE still goes out */
}

int xnet_udp_group_ban_key(const uint8_t public_key[32])
{
    int i, e = XNET_UDP_OK;

    if (!g.up)
        return XNET_UDP_ENOTREADY;
    lock_take(&g.lock);
    if (!banned_key(public_key)) {
        if (g.banned_count < (int)(sizeof g.banned / sizeof g.banned[0]))
            memcpy(g.banned[g.banned_count++], public_key, XNET_CRYPTO_KEY);
        else
            e = XNET_UDP_ENOBUFS;
    }
    for (i = 0; i < MOST_MEMBERS; i++)      /* and out now, if in */
        if (g.members[i].used &&
            ((g.members[i].has_session && !memcmp(g.members[i].peer_key, public_key, 32)) ||
             (g.members[i].pinned && !memcmp(g.members[i].expect_key, public_key, 32))))
            memset(&g.members[i], 0, sizeof g.members[i]);
    lock_give(&g.lock);
    return e;
}

/* ---- the MPLS glue's side (xnet_udp.h "groups over the internet list protocol") ---- */
void xnet_udp_group_set_transport(const xnet_udp_group_transport *transport, xnet_udp_socket *host_socket)
{
    if (!g.up)
        return;
    lock_take(&g.lock);
    if (transport && host_socket) {
        g.tr = *transport;
        g.host_sock = host_socket;
        g.have_tr = 1;
    } else {
        memset(&g.tr, 0, sizeof g.tr);
        g.host_sock = NULL;
        g.have_tr = 0;
        g.inq_count = 0;
        g.outq_count = 0;
    }
    lock_give(&g.lock);
}

int xnet_udp_group_identity(uint8_t public_key[32], uint8_t secret_key[32])
{
    int e;

    if (!g.up)
        return XNET_UDP_ENOTREADY;
    lock_take(&g.lock);
    e = identity_ready();
    if (!e) {
        memcpy(public_key, g.me.public_key, XNET_CRYPTO_KEY);
        memcpy(secret_key, g.me.secret_key, XNET_CRYPTO_KEY);
    }
    lock_give(&g.lock);
    return e;
}

/* A key the service hands us that we must never bind: none, ours, or banned. Caller holds the lock. */
static int key_refused(const uint8_t key[XNET_CRYPTO_KEY])
{
    return !g.group_on || !g.have_tr || banned_key(key) || !memcmp(key, g.me.public_key, XNET_CRYPTO_KEY);
}

int xnet_udp_group_input(const xnet_udp_addr *from, const void *frame, size_t size)
{
    uint8_t out[XNET_CRYPTO_MAX_PAYLOAD];
    xnet_udp_addr who;
    uint16_t dst = 0;
    int n, e = XNET_UDP_OK;

    if (!g.up)
        return XNET_UDP_ENOTREADY;
    lock_take(&g.lock);
    if (!g.group_on || !g.host_sock || size < 3 || size > XNET_CRYPTO_MAX_PACKET || memcmp(frame, "XNG", 3) != 0 ||
        !(member_by_addr(from->ip, from->port, NULL) || (g.group_hosting && size == XNET_HELLO_SIZE))) {
        g.stats.dropped_auth++;
        e = XNET_UDP_EHOSTUNREACH;
    } else {
        n = group_packet(g.host_sock, PATH_HOST, NULL, (const uint8_t *)frame, size, from->ip, from->port, out,
                         sizeof out, &who, &dst);
        if (n >= 0)
            inbound_put(dst, &who, out, (size_t)n);
    }
    lock_give(&g.lock);
    group_flush();
    return e;
}

int xnet_udp_group_punched(const xnet_udp_addr *peer, const uint8_t peer_key[32])
{
    struct group_member *m;
    int e = XNET_UDP_OK;

    if (!g.up)
        return XNET_UDP_ENOTREADY;
    lock_take(&g.lock);
    m = key_refused(peer_key) || !peer->ip ? NULL : member_by_key(peer_key);
    if (!m && !key_refused(peer_key) && peer->ip && g.group_hosting && (m = member_add(peer)) != NULL) {
        m->pinned = 1;                      /* a new joiner the service introduced: its HELLO must carry this key */
        memcpy(m->expect_key, peer_key, XNET_CRYPTO_KEY);
        m->via_host = 1;
    } else if (!m) {
        g.stats.dropped_auth++;             /* not a key we expect: never bound */
        e = XNET_UDP_EHOSTUNREACH;
    } else if (!m->confirmed) {
        member_restart(m, peer, peer_key);  /* nothing proven yet at any address: start over here */
        m->via_host = 1;
        if (!g.group_hosting) {             /* the joiner speaks first; the host waits for its HELLO */
            uint8_t buf[XNET_HELLO_SIZE];
            size_t n = hello_frame(0, m->my_salt, buf);

            if (n && g.host_sock && raw_send(g.host_sock, buf, n, &m->real) == XNET_UDP_OK)
                m->last_hello_ms = now_ms();
        }
    } else if (!(m->real.ip == peer->ip && m->real.port == peer->port)) {
        m->cand = *peer;                    /* used only after a sealed frame from it opens */
        m->has_cand = 1;
        send_to_cand(m);
    }
    lock_give(&g.lock);
    return e;
}

int xnet_udp_group_relay_open(uint32_t channel, const uint8_t peer_key[32])
{
    struct group_member *m = NULL;
    int e = XNET_UDP_OK;

    if (!g.up)
        return XNET_UDP_ENOTREADY;
    lock_take(&g.lock);
    if (key_refused(peer_key) || member_by_channel(channel))
        e = XNET_UDP_EHOSTUNREACH;
    else if (!(m = member_by_key(peer_key))) {
        xnet_udp_addr none = {0, 0};

        if (!g.group_hosting || !(m = member_add(&none)))
            e = XNET_UDP_EHOSTUNREACH;      /* a joiner binds only the key it joined; a host takes new joiners */
        else {
            m->pinned = 1;
            memcpy(m->expect_key, peer_key, XNET_CRYPTO_KEY);
        }
    }
    if (m) {
        m->relay_bound = 1;
        m->relay_channel = channel;
        if (!m->has_session && !g.group_hosting)
            send_hello(NULL, m, 0);
    } else
        g.stats.dropped_auth++;
    lock_give(&g.lock);
    group_flush();
    return e;
}

int xnet_udp_group_relay_data(uint32_t channel, const void *frame, size_t size)
{
    uint8_t out[XNET_CRYPTO_MAX_PAYLOAD];
    struct group_member *m;
    xnet_udp_addr who;
    uint16_t dst = 0;
    int n, e = XNET_UDP_OK;

    if (!g.up)
        return XNET_UDP_ENOTREADY;
    lock_take(&g.lock);
    m = g.group_on ? member_by_channel(channel) : NULL;
    if (!m || size < 3 || size > XNET_UDP_RELAY_MAX_FRAME || memcmp(frame, "XNG", 3) != 0) {
        g.stats.dropped_auth++;             /* an unknown channel, or not one of our frames */
        e = XNET_UDP_EHOSTUNREACH;
    } else {
        n = group_packet(NULL, PATH_RELAY, m, (const uint8_t *)frame, size, 0, 0, out, sizeof out, &who, &dst);
        if (n >= 0)
            inbound_put(dst, &who, out, (size_t)n);
    }
    lock_give(&g.lock);
    group_flush();
    return e;
}

void xnet_udp_group_relay_closed(uint32_t channel)
{
    struct group_member *m;

    if (!g.up)
        return;
    lock_take(&g.lock);
    if ((m = member_by_channel(channel)) != NULL) {
        m->relay_bound = 0;                 /* the member stays: a working direct path carries on, else it times out */
        m->relay_channel = 0;
    }
    lock_give(&g.lock);
}

int xnet_udp_group_member_info(const xnet_udp_addr *standin, xnet_udp_member_info *out)
{
    struct group_member *m;

    memset(out, 0, sizeof *out);
    if (!g.up)
        return XNET_UDP_ENOTREADY;
    lock_take(&g.lock);
    m = g.group_on ? member_by_standin(standin->ip) : NULL;
    if (m) {
        out->path = path_of(m);
        out->confirmed = m->confirmed;
        out->pinned = m->pinned;
        memcpy(out->public_key, m->has_session ? m->peer_key : m->expect_key, XNET_CRYPTO_KEY);
    }
    lock_give(&g.lock);
    return m ? XNET_UDP_OK : XNET_UDP_EHOSTUNREACH;
}

/* Relay frames and service requests queued under the lock go out here, with the lock released. */
static void group_flush(void)
{
    if (!g.up)
        return;
    for (;;) {
        xnet_udp_group_transport tr;
        struct group_outbound o;
        uint8_t key[XNET_CRYPTO_KEY];
        int i, mode = 0, have = 0;

        lock_take(&g.lock);
        tr = g.tr;
        if (!g.have_tr) {
            g.outq_count = 0;
            lock_give(&g.lock);
            return;
        }
        for (i = 0; i < MOST_MEMBERS && !mode; i++)
            if (g.members[i].used && g.members[i].want_reach) {
                mode = g.members[i].want_reach;
                memcpy(key, g.members[i].expect_key, XNET_CRYPTO_KEY);
                g.members[i].want_reach = 0;
            }
        if (!mode && g.outq_count) {
            o = g.outq[0];
            g.outq_count--;
            memmove(&g.outq[0], &g.outq[1], (size_t)g.outq_count * sizeof g.outq[0]);
            have = 1;
        }
        lock_give(&g.lock);
        if (mode) {
            if (tr.reach)
                tr.reach(tr.user, key, mode == 2);
        } else if (have) {
            if (tr.relay_send)
                tr.relay_send(tr.user, o.channel, o.frame, o.len);
        } else
            return;
    }
}

/* Keep-alives and time-outs, by elapsed time (the same at any frame rate). Called from xnet_udp_pump. */
static void group_pump(void)
{
    uint64_t now = now_ms();
    int i;

    lock_take(&g.lock);
    for (i = 0; g.group_on && i < MOST_MEMBERS; i++) {
        struct group_member *m = &g.members[i];

        if (!m->used)
            continue;
        if (now - m->last_heard_ms >= GROUP_TIMEOUT_MS ||
            (g.group_hosting && !m->confirmed && now - m->last_heard_ms >= GROUP_UNCONFIRMED_MS)) {
            memset(m, 0, sizeof *m);
            continue;
        }
        /* a joiner by key whose punch hasn't worked asks for the relay, once */
        if (m->pinned && !g.group_hosting && g.have_tr && !m->direct_ok && !m->relay_bound && !m->asked_relay &&
            now - m->joined_ms >= GROUP_PUNCH_WAIT_MS) {
            m->want_reach = 2;
            m->asked_relay = 1;
        }
        if (path_of(m) == XNET_UDP_PATH_NONE)
            continue;
        if (!m->has_session) {
            if (now - m->last_hello_ms >= GROUP_HELLO_GAP_MS * 4 && !g.group_hosting)
                send_hello(NULL, m, 0);
        } else if (now - m->last_sent_ms >= GROUP_KEEPALIVE_MS)
            send_sealed(NULL, m, XNET_CRYPTO_KEEPALIVE, 0, 0, NULL, 0);
    }
    lock_give(&g.lock);
    group_flush();
}

void xnet_udp_get_stats(xnet_udp_stats *out)
{
    lock_take(&g.lock);
    *out = g.stats;
    lock_give(&g.lock);
}
