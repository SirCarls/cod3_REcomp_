/* xnet_udp.h: the shared native network layer for the console ports (Big Red One, Finest Hour, Call of Duty 3).
 * Each game's own system-link code (Demonware bdNet/bdSocket in BRO and CoD3, cXboxSocket in FH) keeps running
 * unchanged. Each game's glue maps its socket, XNet and Winsock calls onto this layer, and this layer puts them on real
 * host UDP sockets (POSIX on Linux, Winsock on Windows; the same results under Wine).
 *
 * [waw-decomp/bro1-native1] 2026-12-14 API DRAFT, nothing built yet. Ownership (coordinator, 2026-12-14): BRO's lane
 * owns this layer and LAN discovery. The menus thread owns the menukit host/join/browser page and the F2 SERVERS tab.
 * The CoD3 lane owns the internet list (heartbeat/getservers/getstatus). Plan: proof/MP-PLAN.md.
 *
 * Design: CoD3's SDK patches 0025 (host sockets, SO_BROADCAST and FIONBIO, Winsock error numbers everywhere,
 * net_interface), 0209 (the discovery broadcast also sent to named peers) and 0211 (LAN only, plus named peers). On top
 * of those, the owner's online design (dev/agents/memory-360/MP-SAFETY-INFRA.md 4.3-4.7):
 *  - A "virtual system link". Every peer appears to the game as a stand-in private address (XNET_UDP_STANDIN_*). The
 *    game sends to that address; this layer delivers the packet to the peer's real endpoint, or through the relay.
 *    Replies come back from the stand-in.
 *  - Direct connect first. A relay fallback hides IP addresses and carries strict-NAT peers.
 *  - Internet packets are authenticated and encrypted with libsodium: X25519 key agreement, ChaCha20-Poly1305, one key
 *    pair per install. Packets from outside the group, altered, or with a repeated nonce are dropped before the game
 *    sees them.
 *  - On a LAN with no group, packets go out plain, exactly as the console sent them. That is the game's own wire
 *    format, so LAN play between copies needs nothing else.
 *
 * Rules: no guest addresses here, no frame counting (every timeout is in milliseconds on xnative_clock), results are
 * Winsock error numbers (XNET_UDP_E*) on every host, because the games map those numbers themselves. Thread safety:
 * any function from any thread; a socket is used by one thread at a time (as on the console).
 * Third-party code is reference only: the CoD2-BRO loader's lan.cpp/xnet.cpp ideas are facts, not code. */
#ifndef XNET_UDP_H
#define XNET_UDP_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- results: Winsock numbers on every host (0 = ok) ---- */
enum {
    XNET_UDP_OK = 0,
    XNET_UDP_EINTR = 10004,
    XNET_UDP_EACCES = 10013,
    XNET_UDP_EINVAL = 10022,
    XNET_UDP_EWOULDBLOCK = 10035,
    XNET_UDP_EMSGSIZE = 10040,
    XNET_UDP_EADDRINUSE = 10048,
    XNET_UDP_EADDRNOTAVAIL = 10049,
    XNET_UDP_ENETDOWN = 10050,
    XNET_UDP_ENETUNREACH = 10051,
    XNET_UDP_ECONNRESET = 10054,
    XNET_UDP_ENOBUFS = 10055,        /* a table is full (group members, bans) */
    XNET_UDP_EHOSTUNREACH = 10065,   /* a peer this layer refuses (not on the LAN, not in the group): as patch 0211 */
    XNET_UDP_ENOTREADY = 10091       /* the layer is off (net.enabled 0), as bro_no_online.c answers today */
};

/* ---- addresses: IPv4 as the consoles used it, in network byte order, port in host order ---- */
typedef struct xnet_udp_addr {
    uint32_t ip;        /* network byte order; for a group peer, its stand-in address */
    uint16_t port;
} xnet_udp_addr;

/* Stand-in range for group peers: 10.88.0.0/16 (inside 10/8, which the games treat as local). Peer n is 10.88.x.y. */
#define XNET_UDP_STANDIN_NET   0x0A580000u
#define XNET_UDP_STANDIN_MASK  0xFFFF0000u

/* ---- start-up ---- */
typedef struct xnet_udp_config {
    const char *interface_ip;   /* "net_interface": the host address to bind and broadcast from; NULL/"" = auto */
    int lan_only;               /* "net_lan_only" (0211): 1 = only the local network and named peers get in */
    const char *named_peers;    /* "net_broadcast_peers" (0209): "a.b.c.d[:port],..." also get every broadcast */
    uint16_t port_offset;       /* copies on one PC (0209): added to every port this game binds */
    const char *key_dir;        /* where this install's key pair lives (the game's userdata); NULL = no internet */
    const char *build_id;       /* the game and build, so mismatched copies refuse each other before play */
} xnet_udp_config;

/* Once per process, before the game's WSAStartup/XNetStartup glue answers. Returns 0 or XNET_UDP_ENOTREADY. */
int  xnet_udp_startup(const xnet_udp_config *config);
void xnet_udp_cleanup(void);

/* The values the game's XNetGetTitleXnAddr / XNetGetEthernetLinkStatus glue answers with. */
/* "host[:port]": an IPv4 address or a host name (getaddrinfo, IPv4 only); port 0 when none is given. 0 on success,
 * XNET_UDP_EINVAL for a malformed text or a port outside 1..65535, XNET_UDP_EHOSTUNREACH if the name doesn't resolve.
 * Blocking while a name is looked up: call it off the game's frame (the list client does it once per setting). */
int  xnet_udp_resolve(const char *text, xnet_udp_addr *out);
int  xnet_udp_local_addr(xnet_udp_addr *out);   /* the address peers see on the LAN (or this one's stand-in) */
int  xnet_udp_link_up(void);                    /* 1 when a usable interface exists */

/* ---- sockets (what socket/bind/setsockopt/ioctlsocket/sendto/recvfrom/closesocket map to) ---- */
typedef struct xnet_udp_socket xnet_udp_socket;

enum { XNET_UDP_PLAIN = 0, XNET_UDP_VDP = 1, XNET_UDP_VDP_LE = 2 };   /* _LE: the original Xbox's, length in x86 order */
                                                  /* VDP (the console's voice/data protocol 254): a UDP datagram whose
                                                   first 2 bytes give the game-data length; carried as plain UDP */

int  xnet_udp_open(int kind, xnet_udp_socket **out);              /* non-blocking, SO_BROADCAST allowed */
/* 1 when a VDP datagram's 2-byte game data length (big-endian) is no more than what follows it. A VDP socket checks
 * every datagram both ways with it (a bad one is dropped on receive, EINVAL on send); game glue that parses VDP
 * itself calls it too. */
int  xnet_udp_vdp_header_ok(const void *data, size_t size);
int  xnet_udp_vdp_le_header_ok(const void *data, size_t size);
int  xnet_udp_bind(xnet_udp_socket *s, uint16_t port);            /* 0 = any; port_offset applied;
                                                                  * 1-1023 go on the wire as 30001-31023 */
int  xnet_udp_set_broadcast(xnet_udp_socket *s, int on);
int  xnet_udp_set_nonblocking(xnet_udp_socket *s, int on);        /* blocking waits are capped by timeout_ms below */
/* to->ip 0xFFFFFFFF = broadcast: the real LAN broadcast, plus every named peer and group member (0209 fan-out). */
int  xnet_udp_send(xnet_udp_socket *s, const void *data, size_t size, const xnet_udp_addr *to);
/* Returns the size read (>= 0) or -error. Only allowed senders get through (0211 and the group filter); from is
 * the sender's LAN address or stand-in. timeout_ms: 0 = poll, < 0 = the socket's own mode. */
int  xnet_udp_recv(xnet_udp_socket *s, void *data, size_t size, xnet_udp_addr *from, int timeout_ms);
void xnet_udp_close(xnet_udp_socket *s);

/* ---- XNet security association calls the games make (XNetRegisterKey, XNetXnAddrToInAddr, XNetConnect,
 *      XNetGetConnectStatus): on a LAN they are plain maps; in a group they name a member ---- */
enum { XNET_UDP_CONN_IDLE = 0, XNET_UDP_CONN_PENDING = 1, XNET_UDP_CONN_CONNECTED = 2, XNET_UDP_CONN_LOST = 3 };
int  xnet_udp_connect(const xnet_udp_addr *peer);          /* starts the handshake (or hole punch) to that peer */
int  xnet_udp_connect_status(const xnet_udp_addr *peer);   /* XNET_UDP_CONN_* */

/* ---- LAN discovery, for the native browser (menus thread) ----
 * The game's own system-link query (BRO and CoD3: bdNet discovery, broadcast to UDP 50000; FH: CSystemLinkQuery)
 * still runs. The game glue reports what it heard, and the browser reads one list. A PC-style "getinfo" answer on
 * the game port (CoD3 lane's protocol) can fill the same list. */
/* One entry, shaped for the menus thread's list (menukit::pc::Server): plain C so their C++ wraps it. */
#define XNET_UDP_TEXT 65          /* list text: 64 bytes of cleaned UTF-8 + the terminator (the codec's field size) */
typedef struct xnet_udp_server {
    xnet_udp_addr addr;     /* taken from the socket the reply came in on, NEVER from the packet's contents */
    char addr_text[22];     /* "a.b.c.d:port", the same address */
    char game[XNET_UDP_TEXT];   /* game id: "bro", "cod3mp", "fh", ... (refused for join if not this game) */
    char name[XNET_UDP_TEXT];   /* cleaned: valid UTF-8, no control characters, 64 bytes at most */
    char map[XNET_UDP_TEXT];
    char mode[XNET_UDP_TEXT];
    uint8_t players, max_players;
    uint8_t password;       /* 1 = the host asks for a password */
    uint8_t modded;
    uint8_t lan;            /* 1 = heard on the LAN, 0 = from a list server or direct entry */
    uint32_t protocol;      /* the game's protocol/version number; a mismatch is shown, not joined */
    int ping_ms;            /* measured by this client, -1 until measured; never taken from a list server */
    uint64_t seen_ms;       /* xnative_clock milliseconds when last heard */
} xnet_udp_server;

/* The one LAN codec, the same for every game of the project (moved 2026-12-14 from the menus thread's draft
 * menukit_pc.h namespace lan, which it replaces; the game text keeps the games apart). One UDP datagram each way:
 *   query:  "CODL" u8 version=1 u8 type=1 u32 nonce           text game
 *   info:   "CODL" u8 version=1 u8 type=2 u32 nonce (echoed)  text game, name, map, mode; u8 players, u8 max,
 *           u8 flags (1 = password); u32 protocol; u16 port (the port to join on: the sender's address + this)
 * Text is a u8 length + UTF-8 bytes, at most XNET_UDP_LAN_MAX_FIELD bytes; numbers are little-endian. Nothing trusts
 * the bytes: a short, long or malformed datagram, bad UTF-8 or a control character is refused whole. The sender's
 * address always comes from the socket, never from the message. These carry the PC-style browser query; the game's
 * own discovery packets (bdNet on UDP 50000, FH's CSystemLinkQuery) stay the game's and reach the list through
 * xnet_udp_lan_report. */
#define XNET_UDP_LAN_MAX_DATAGRAM 512u
#define XNET_UDP_LAN_VERSION      1u
#define XNET_UDP_LAN_MAX_FIELD    64u
/* The query is padded with zeros to exactly this size, the largest info reply (head 10 + 4 texts of 1 + 64 + 9), so
 * an answer is never bigger than the query that asked for it (no amplification); the decoder takes only this size
 * with all-zero padding. Answers stay at most 4 a second per asker. */
#define XNET_UDP_LAN_QUERY_SIZE   (10u + 4u * (1u + XNET_UDP_LAN_MAX_FIELD) + 9u)
/* Browser list: at most this many rows from one address (one host may run a few games; more is spam). */
#define XNET_UDP_LIST_PER_ADDRESS 4

typedef struct xnet_udp_lan_query {
    uint32_t nonce;
    char game[XNET_UDP_LAN_MAX_FIELD + 1];
} xnet_udp_lan_query;

typedef struct xnet_udp_lan_info {
    uint32_t nonce;
    char game[XNET_UDP_LAN_MAX_FIELD + 1], name[XNET_UDP_LAN_MAX_FIELD + 1];
    char map[XNET_UDP_LAN_MAX_FIELD + 1], mode[XNET_UDP_LAN_MAX_FIELD + 1];
    uint8_t players, max_players, password;
    uint32_t protocol;
    uint16_t port;
} xnet_udp_lan_info;

/* Encoders write at most XNET_UDP_LAN_MAX_DATAGRAM bytes (text is cleaned and cut on the way out) and return the
 * size, or 0 when `size` is too small. Decoders return 1 for a valid datagram (out filled), 0 otherwise. */
size_t xnet_udp_lan_encode_query(const xnet_udp_lan_query *query, uint8_t *out, size_t size);
size_t xnet_udp_lan_encode_info(const xnet_udp_lan_info *info, uint8_t *out, size_t size);
int    xnet_udp_lan_decode_query(const uint8_t *data, size_t size, xnet_udp_lan_query *out);
int    xnet_udp_lan_decode_info(const uint8_t *data, size_t size, xnet_udp_lan_info *out);

/* A host answers at most XNET_UDP_LAN_REPLIES_PER_SECOND queries from one address, so a spoofed flood can't use it as
 * an amplifier. It tracks XNET_UDP_LAN_MAX_TRACKED senders; when all of them are fresh, nobody new is answered that
 * second. Keyed by the sender's address text. Not locked: one per socket, used by its own thread. */
#define XNET_UDP_LAN_REPLIES_PER_SECOND 4
#define XNET_UDP_LAN_MAX_TRACKED        256
typedef struct xnet_udp_reply_limit {
    struct { char from[48]; uint64_t window_ms; int count; } entry[XNET_UDP_LAN_MAX_TRACKED];
    int used;
} xnet_udp_reply_limit;
void xnet_udp_reply_limit_init(xnet_udp_reply_limit *limit);
int  xnet_udp_reply_limit_allow(xnet_udp_reply_limit *limit, const char *from, uint64_t now_ms);

/* Untrusted text cleaned for the list: valid UTF-8 only, no control characters (C0, DEL, C1), cut between
 * characters at `max_bytes`. Returns the bytes written (out is always terminated when out_size > 0). */
size_t xnet_udp_clean_text(const char *in, size_t in_size, char *out, size_t out_size, size_t max_bytes);

/* Browser calls: start a query for one game; entries arrive through the callback (on the caller's thread, from
 * xnet_udp_pump) or by polling the list. */
/* The PC-style query goes to UDP XNET_UDP_LAN_QUERY_PORT (broadcast, plus each named peer); a copy that hosts answers
 * there with the info set below. Opt-in: nothing is bound on that port and nothing is answered until a game calls
 * xnet_udp_lan_set_host_info (NULL stops it). XNET_UDP_LAN_QUERY_PORT is not the games' own discovery port (UDP 50000:
 * bdDiscovery in BRO and CoD3, request 0x1A / reply 0x1B in CoD3), which this layer never binds, answers or filters
 * apart from 0211's peer rule; a game that keeps its own discovery (CoD3, for 360 cross-play) simply never sets host
 * info and never starts a CODL query. */
#define XNET_UDP_LAN_QUERY_PORT  50001u
void xnet_udp_lan_set_host_info(const xnet_udp_lan_info *info);
void xnet_udp_lan_start_query(const char *game);
void xnet_udp_lan_set_callback(void (*on_entry)(const xnet_udp_server *entry, void *user), void *user);
void xnet_udp_lan_cancel(void);
void xnet_udp_pump(void);     /* runs the layer's own sockets (queries, list server, pings): call once a frame;
                                 it does work by elapsed time, never by how often it is called */

/* Join: direct first, relay fallback. Status through xnet_udp_join_status until CONNECTED or REFUSED. */
enum { XNET_UDP_JOIN_IDLE = 0, XNET_UDP_JOIN_CONNECTING, XNET_UDP_JOIN_DIRECT, XNET_UDP_JOIN_RELAY,
       XNET_UDP_JOIN_REFUSED };
enum { XNET_UDP_REFUSED_NONE = 0, XNET_UDP_REFUSED_PASSWORD, XNET_UDP_REFUSED_FULL, XNET_UDP_REFUSED_VERSION,
       XNET_UDP_REFUSED_BANNED, XNET_UDP_REFUSED_TIMEOUT, XNET_UDP_REFUSED_UNREACHABLE };
int  xnet_udp_join(const char *address, const char *password);   /* "host[:port]"; 0 or an error */
int  xnet_udp_join_status(int *refused_reason);                  /* XNET_UDP_JOIN_* */
/* The refusal as short English text for the browser: always a static, NUL-terminated string of at most 31 bytes;
 * an unknown value gives "refused". The reason itself is always one of XNET_UDP_REFUSED_* (clamped). */
const char *xnet_udp_refused_text(int refused_reason);
void xnet_udp_join_cancel(void);
/* How a join reaches the game: the game glue registers its "connect <address>[:port]" path, which puts the host into
 * the game's own system-link list (CoD3's connect command; BRO and FH the same through their glue). */
void xnet_udp_set_add_host_hook(int (*add_host)(const xnet_udp_addr *host, void *user), void *user);

/* ---- for the internet list (CoD3 lane): never raw out-of-band packets on a game socket ---- */
/* A host-side socket owned by the port layer, separate from every game socket, bound on the same interface as
 * net_interface picks. The list protocol (heartbeat, list query) runs only here. */
int  xnet_udp_host_open(uint16_t port, xnet_udp_socket **out);   /* port 0 = any; not visible to the game */
/* Let an address in under net_lan_only, as 0211 lets named peers in: the list server, and hosts found by it. */
int  xnet_udp_admit(const xnet_udp_addr *peer, int seconds);     /* 0 = until cleanup */
/* The game port this copy listens on (3074, plus 0209's per-copy offset), for heartbeats to announce. */
uint16_t xnet_udp_game_port(void);
#define XNET_UDP_GAME_PORT       3074u
#define XNET_UDP_DISCOVERY_PORT  50000u

void xnet_udp_lan_report(const xnet_udp_server *server);     /* game glue: one reply from the game's own query */
int  xnet_udp_lan_list(xnet_udp_server *out, int most);      /* browser: the current list, newest first */
void xnet_udp_set_refresh_hook(void (*query)(void));         /* game glue: how to run the game's own query */

/* ---- groups: direct connect, invites, relay (internet; phases 1-2 of MP-SAFETY-INFRA 4.5) ---- */
typedef struct xnet_udp_group_config {
    const char *meet_server;    /* "host:port" of a meeting/list server anyone can run; NULL = the default setting */
    const char *invite_code;    /* "XNG1-<key hex>[@host:port]": join that host, pinned to its key */
    const char *direct;         /* "host:port": connect straight to this address (the browser's Direct connect) */
    int relay;                  /* 0 = direct, relay only if hole punching fails; 1 = always relay (hides IP) */
} xnet_udp_group_config;

int  xnet_udp_group_join(const xnet_udp_group_config *config);   /* members become stand-ins; broadcasts fan out */
int  xnet_udp_group_host(const char *meet_server, char *invite_out, size_t invite_size);
void xnet_udp_group_leave(void);
int  xnet_udp_group_ban_key(const uint8_t public_key[32]);       /* host ban list, by key (works across IP changes) */

/* ---- groups over the internet list protocol (MPLS, xplat/listserver): invites, hole punch, relay ----
 * One identity: the per-install X25519 key in key_dir is this layer's group key AND the MPLS identity, so a listed
 * row's host_pk is the key the host's group HELLO must carry. Invites name that key:
 *     "XNG1-" + 64 hex digits [+ "@host:port" for a direct address]
 * A member joined by invite is pinned to the key: a HELLO with any other key is refused (no fallback), and the member
 * counts as connected only after its first sealed frame opens (it holds the key's secret). [bro1-native1 12-15] */
#define XNET_UDP_INVITE_SIZE 70u                 /* "XNG1-" + 64 hex + NUL, without an address */
#define XNET_UDP_RELAY_MAX_FRAME 1100u           /* MPLS_RELAY_MAX_PAYLOAD: a relayed frame is never split */
/* game bytes per relayed datagram: frame - frame head 22 - tag 16 - inner ports 4. Bigger sends to a member that is
 * on the relay get XNET_UDP_EMSGSIZE (the game's packet is dropped, as on a too-small path MTU). */
#define XNET_UDP_RELAY_MAX_DATA (XNET_UDP_RELAY_MAX_FRAME - 22u - 16u - 4u)

/* How the layer reaches the meeting/list service. Set by the MPLS glue (mpls_xnet) after mpls_xnet_start; the
 * callbacks are never called while the layer holds its lock, so they may call back into the layer. */
typedef struct xnet_udp_group_transport {
    void *user;
    /* ask the service to reach a member by key: relay 0 = hole punch (-> xnet_udp_group_punched), 1 = open a relay
     * channel (-> xnet_udp_group_relay_open) */
    int (*reach)(void *user, const uint8_t peer_key[32], int relay);
    /* send one sealed frame (<= XNET_UDP_RELAY_MAX_FRAME) on a relay channel */
    int (*relay_send)(void *user, uint32_t channel, const void *frame, size_t size);
} xnet_udp_group_transport;

/* host_socket: the socket MPLS runs on (xnet_udp_host_open); group frames to punched members go out from it, so they
 * use the NAT mapping the punch opened. NULL transport removes it. */
void xnet_udp_group_set_transport(const xnet_udp_group_transport *transport, xnet_udp_socket *host_socket);
/* This install's group identity (loaded from key_dir on first use), for mpls_keypair_from_secret. */
int  xnet_udp_group_identity(uint8_t public_key[32], uint8_t secret_key[32]);
/* The MPLS glue's hooks. Each returns XNET_UDP_OK or a refusal (counted in dropped_auth):
 *  input:       an "XNG" datagram that came in on the host socket (mpls_xnet_set_xng_hook);
 *  punched:     the service introduced us and a punch from `peer` arrived; bound only if peer_key is the key that
 *               member is expected to have (the listed key for a joiner; a host takes a new joiner's key);
 *               the address is used only after a sealed frame from it opens;
 *  relay_open:  a relay channel to peer_key opened; bound to that member by key, never by the relay's address;
 *  relay_data:  bytes from a channel: the same "XNG" check and open under that member's session as direct frames;
 *  relay_closed: the channel is gone; the member stays while a direct path works. */
int  xnet_udp_group_input(const xnet_udp_addr *from, const void *frame, size_t size);
int  xnet_udp_group_punched(const xnet_udp_addr *peer, const uint8_t peer_key[32]);
int  xnet_udp_group_relay_open(uint32_t channel, const uint8_t peer_key[32]);
int  xnet_udp_group_relay_data(uint32_t channel, const void *frame, size_t size);
void xnet_udp_group_relay_closed(uint32_t channel);

enum { XNET_UDP_PATH_NONE = 0, XNET_UDP_PATH_DIRECT = 1, XNET_UDP_PATH_PUNCHED = 2, XNET_UDP_PATH_RELAY = 3 };
typedef struct xnet_udp_member_info {
    int path;           /* XNET_UDP_PATH_*: how frames to it go now */
    int confirmed;      /* a sealed frame from it opened */
    int pinned;         /* joined by key (invite, listing, relay): any other key is refused */
    uint8_t public_key[32];
} xnet_udp_member_info;
/* For the F2 SERVERS tab and tests: a member by its stand-in address. XNET_UDP_EHOSTUNREACH if there is none. */
int  xnet_udp_group_member_info(const xnet_udp_addr *standin, xnet_udp_member_info *out);

/* Counters for the F2 SERVERS tab and run summaries: packets sent/received, dropped (filter, tag, replay), relayed. */
typedef struct xnet_udp_stats {
    uint64_t sent, received, dropped_filter, dropped_auth, dropped_replay, relayed;
    uint64_t dropped_size;      /* bigger than the receiver's buffer: dropped whole, never handed over cut short */
    uint64_t dropped_flood;     /* over the per-sender rate (XNET_UDP_FLOOD_*): dropped before any parsing */
} xnet_udp_stats;

/* Per-sender receive limits (time-based, so the same at any frame rate). A sender over its rate in a one-second
 * window has the rest of that window's packets dropped; 256 senders are tracked, the stalest forgotten first. Far
 * above any real game's rate (a busy host gets well under 100 packets a second from one player). */
#define XNET_UDP_FLOOD_GAME_PER_SECOND 1000
#define XNET_UDP_FLOOD_HOST_PER_SECOND 64
#define XNET_UDP_FLOOD_TRACKED         256
void xnet_udp_get_stats(xnet_udp_stats *out);

#ifdef __cplusplus
}
#endif

#endif /* XNET_UDP_H */
