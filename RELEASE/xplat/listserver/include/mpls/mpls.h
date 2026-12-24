/* mpls.h: the project's multiplayer list server protocol ("MPLS"), shared by Call of Duty 3, Big Red One and
 * Finest Hour (and any later port). The wire format and its reasons are in ../../PROTOCOL.md.
 *
 * What it is: an open list ("master") server that anyone can run, with an optional official one. Hosts that choose to
 * be listed send heartbeats; browsers ask for the list one page at a time, then ask each host for its status
 * directly (that exchange is also the ping). When two players can't reach each other, the server introduces them
 * for a UDP hole punch, and as a last resort relays their (already end-to-end encrypted) datagrams.
 * Every packet after a stateless anti-spoof cookie exchange is authenticated and encrypted with libsodium
 * (X25519, BLAKE2b, ChaCha20-Poly1305 IETF), with per-direction counters and a replay window.
 *
 * Shape: "sans I/O". The library never opens a socket and never reads a clock by itself. The caller hands it every
 * datagram it received (mpls_node_input), calls mpls_node_update now and then, and gives it a send callback. Times
 * are milliseconds on a monotonic clock passed in by the caller (mpls_now_ms() is one): nothing here counts frames or
 * calls, so it behaves the same at any frame rate. In a game the send callback and the receive loop are the shared
 * UDP layer's host-side socket (xnet_udp_host_open, xnet_udp_send/recv, xnet_udp_admit: see mpls_xnet_udp.h); the
 * standalone server uses its own dual-stack sockets (server/).
 *
 * Threads: one mpls_node is used by one thread at a time. Different nodes are independent.
 * [mp-listserver] 2026-12-14. Project code, MIT. libsodium (ISC) is used as a library, nothing copied. */
#ifndef MPLS_H
#define MPLS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- constants ---- */
#define MPLS_VERSION            1u
#define MPLS_MAX_DATAGRAM       1200u   /* every packet fits a 1280-byte IPv6 minimum MTU minus IP/UDP headers */
#define MPLS_DEFAULT_PORT       27950u  /* the server's UDP port when an address gives none */
#define MPLS_KEY_BYTES          32u
#define MPLS_TOKEN_BYTES        16u
#define MPLS_MAX_TEXT           64u     /* name, map, mode: bytes of UTF-8 (the menus' kMaxText) */
#define MPLS_MAX_BUILD          32u
#define MPLS_MAX_PLAYER_NAME    32u
#define MPLS_MAX_PLAYERS        32u
#define MPLS_MAX_BROWSER        2048    /* rows a browser keeps (the menus' kMaxServers) */
#define MPLS_RELAY_MAX_PAYLOAD  1100u   /* the biggest datagram the relay carries */

/* Results: 0 ok, negative = error. */
enum {
    MPLS_OK = 0,
    MPLS_EINVAL = -1,     /* bad argument */
    MPLS_ENOMEM = -2,
    MPLS_EFULL = -3,      /* a table is full */
    MPLS_ENOTCONN = -4,   /* no session to the server yet (it is being made: try again later) */
    MPLS_ETIMEDOUT = -5,
    MPLS_EKEY = -6,       /* the server's key isn't the one pinned for it */
    MPLS_ERATE = -7,      /* the server refused: too fast */
    MPLS_ENOTFOUND = -8,
    MPLS_EVERSION = -9,   /* the server speaks another protocol version */
    MPLS_ESIZE = -10,
    MPLS_ECRYPTO = -11,   /* libsodium failed to start */
    MPLS_EBUSY = -12,
    MPLS_ECANCELED = -13
};
const char *mpls_strerror(int result);   /* a short reason, for the browser's "failed" line */

/* Game ids (one byte in every header; a server lists games apart). New ports take the next number. */
enum {
    MPLS_GAME_ANY = 0, MPLS_GAME_COD3 = 1, MPLS_GAME_BRO = 2, MPLS_GAME_FH = 3, MPLS_GAME_WAW = 4,
    MPLS_GAME_COD2 = 5, MPLS_GAME_COD4 = 6, MPLS_GAME_BO1 = 7, MPLS_GAME_UO = 8, MPLS_GAME_CLASSIC = 9,
    MPLS_GAME_COUNT
};
const char *mpls_game_name(uint8_t game);      /* "cod3mp", "bro", "fh", ... (the menus' game ids); "" if unknown */
uint8_t     mpls_game_from_name(const char *name);   /* MPLS_GAME_ANY if unknown */

/* ---- addresses: IPv4 and IPv6, bytes in network order, port in host order ---- */
typedef struct mpls_addr {
    uint8_t family;      /* 4, 6, or 0 = none */
    uint8_t ip[16];      /* IPv4 uses ip[0..3] */
    uint16_t port;
} mpls_addr;
/* "1.2.3.4", "1.2.3.4:27950", "[2001:db8::1]:27950", "2001:db8::1" (no port). Numbers only, no DNS: the caller
 * resolves names (the server tool does; a game's setting holds what its glue resolved). 0 ok, MPLS_EINVAL. */
int    mpls_addr_parse(const char *text, uint16_t default_port, mpls_addr *out);
size_t mpls_addr_format(const mpls_addr *addr, char *out, size_t out_size);   /* "1.2.3.4:5" / "[::1]:5" */
int    mpls_addr_equal(const mpls_addr *a, const mpls_addr *b);
int    mpls_addr_from_ipv4(uint32_t ip_network_order, uint16_t port, mpls_addr *out);

/* ---- keys: one X25519 key pair per install (the game's userdata) and one per server ---- */
typedef struct mpls_keypair {
    uint8_t pk[MPLS_KEY_BYTES], sk[MPLS_KEY_BYTES];
} mpls_keypair;
int    mpls_init(void);                               /* sodium_init; 0 ok or MPLS_ECRYPTO. Call once, any thread */
void   mpls_keypair_generate(mpls_keypair *out);
int    mpls_keypair_from_secret(const uint8_t sk[MPLS_KEY_BYTES], mpls_keypair *out);
size_t mpls_key_to_text(const uint8_t key[MPLS_KEY_BYTES], char *out, size_t out_size);   /* 64 hex digits */
int    mpls_key_from_text(const char *text, uint8_t key[MPLS_KEY_BYTES]);
/* A server setting: "host:port" or "host:port#<64 hex digits of its public key>" (the key pins it). */
int    mpls_server_setting_parse(const char *text, mpls_addr *addr, uint8_t pk[MPLS_KEY_BYTES], int *pk_known);

uint64_t mpls_now_ms(void);   /* a monotonic millisecond clock (CLOCK_MONOTONIC / QueryPerformanceCounter) */

/* ---- what a host announces and what a browser shows ---- */
enum {
    MPLS_SERVER_PASSWORD = 1, MPLS_SERVER_MODDED = 2, MPLS_SERVER_HARDCORE = 4, MPLS_SERVER_DEDICATED = 8,
    MPLS_SERVER_RELAY_OK = 16,        /* the host takes players through the relay when a direct path fails */
    MPLS_SERVER_CONSOLE_PEERS = 32    /* the match has Xbox 360 peers behind a bridge (shown, never trusted) */
};
typedef struct mpls_server_info {
    uint16_t game_port;          /* the port the game itself listens on (xnet_udp_game_port) */
    uint32_t protocol;           /* the game's network version: a different one can't be joined */
    uint8_t players, max_players, flags;  /* MPLS_SERVER_* */
    char name[MPLS_MAX_TEXT + 1], map[MPLS_MAX_TEXT + 1], mode[MPLS_MAX_TEXT + 1];
    char build[MPLS_MAX_BUILD + 1];
} mpls_server_info;

typedef struct mpls_player {
    char name[MPLS_MAX_PLAYER_NAME + 1];
    int16_t score;
    uint16_t ping_ms;
} mpls_player;

/* One browser row (what the menus' menukit::pc::Server is filled from). */
typedef struct mpls_browser_entry {
    mpls_addr addr;              /* the host's list endpoint as the server saw it: taken from a socket, never a packet */
    char addr_text[48];          /* addr as text: the row key */
    uint8_t host_pk[MPLS_KEY_BYTES];
    uint8_t game;                /* MPLS_GAME_* (mpls_game_name for the text id) */
    mpls_server_info info;       /* from the list, then replaced by the host's own status reply */
    int ping_ms;                 /* measured by this client; -1 until measured. Never taken from the server */
    uint8_t has_status;          /* 1 once the host answered us directly */
    uint8_t player_count;        /* entries in players[] (only with has_status) */
    mpls_player players[MPLS_MAX_PLAYERS];
    uint64_t seen_ms;
    uint32_t generation;         /* the browser generation that last changed this row */
} mpls_browser_entry;

/* Refresh filters (the menus' ServerFilter). */
enum { MPLS_FILTER_HIDE_FULL = 1, MPLS_FILTER_HIDE_EMPTY = 2, MPLS_FILTER_HIDE_PASSWORD = 4 };

/* ---- the node: one per process role (a game client, or the server) ---- */
enum {
    MPLS_ROLE_MASTER = 1,    /* keeps the list, answers getservers, introduces peers */
    MPLS_ROLE_RELAY = 2,     /* forwards datagrams between two of its sessions */
    MPLS_ROLE_CLIENT = 4     /* a game: may host (heartbeats, answers getstatus) and browse */
};

typedef struct mpls_limits {
    int max_sessions;                /* server 16384, client 256 */
    int max_listings;                /* server 16384 */
    int max_listings_per_ip;         /* 16 (hosts behind one NAT) */
    int max_sessions_per_ip;         /* 64 */
    int max_relay_channels;          /* 4096 */
    int max_relay_channels_per_session;   /* 4 */
    uint32_t relay_bytes_per_second; /* per channel, each way: 64 KiB/s (the game uses 3-10 KB/s a player) */
    uint32_t packets_per_second;     /* per source IP (/32 IPv4, /64 IPv6): 30, burst 2x */
    uint32_t handshakes_per_second;  /* all sources together (X25519 costs CPU): 2000 */
    uint32_t heartbeat_interval_ms;  /* what the server asks hosts for: 15000 */
    uint32_t heartbeat_min_interval_ms; /* faster heartbeats are refused: 4000 */
    uint32_t listing_expiry_ms;      /* a listing goes this long after its last heartbeat: 45000 */
    uint32_t session_idle_ms;        /* a session nobody used goes: 90000 */
    uint32_t relay_idle_ms;          /* 30000 */
    int max_listings_per_key;        /* 4; and one per (key, game): a newer session's heartbeat replaces the older */
    int max_bans;                    /* the ban table's fixed size: server 65536, client 4096 */
} mpls_limits;
void mpls_limits_server_default(mpls_limits *out);
void mpls_limits_client_default(mpls_limits *out);

typedef struct mpls_callbacks {
    void *user;
    /* Required: put one datagram on the wire. Return value ignored (UDP: loss is normal). */
    void (*send)(void *user, const mpls_addr *to, const uint8_t *data, size_t size);
    /* Client: the first key a server without a pinned key answered with (trust on first use): store it with the
     * setting so a later change is noticed. Optional. */
    void (*on_server_key)(void *user, const mpls_addr *server, const uint8_t pk[MPLS_KEY_BYTES]);
    /* Client, browser: a row was added or changed (also through mpls_node_browser_list). Optional. */
    void (*on_browser_entry)(void *user, const mpls_browser_entry *entry);
    /* Client, join path: the server introduced us to a peer and a punch packet from it arrived: the address works
     * directly. The game glue admits it (xnet_udp_admit) and hands it to the join. Optional. */
    void (*on_punched)(void *user, const mpls_addr *peer, const uint8_t peer_pk[MPLS_KEY_BYTES]);
    /* Client: a relay channel to the peer with that key is open (both ends get it), its data, its end. Optional. */
    void (*on_relay_open)(void *user, uint32_t channel, const uint8_t peer_pk[MPLS_KEY_BYTES]);
    void (*on_relay_data)(void *user, uint32_t channel, const uint8_t *data, size_t size);
    void (*on_relay_closed)(void *user, uint32_t channel);
    /* Both: a line for the log. Optional. */
    void (*on_log)(void *user, const char *line);
} mpls_callbacks;

typedef struct mpls_node_config {
    uint32_t roles;                  /* MPLS_ROLE_* */
    uint8_t game;                    /* client: its MPLS_GAME_*; server: ignored */
    mpls_keypair identity;           /* this install's or this server's key pair */
    mpls_limits limits;              /* from mpls_limits_*_default, changed as wanted */
    mpls_callbacks callbacks;
    /* client: the list server (a setting: anyone's server can be used) */
    mpls_addr server;
    uint8_t server_pk[MPLS_KEY_BYTES];
    int server_pk_known;             /* 0 = trust the first key it answers with (on_server_key) */
} mpls_node_config;

typedef struct mpls_node mpls_node;

mpls_node *mpls_node_create(const mpls_node_config *config, uint64_t now_ms);   /* NULL on bad config / memory */
void mpls_node_destroy(mpls_node *node);
/* Every datagram that arrived on the node's socket. Anything malformed, spoofed, replayed or too fast is dropped
 * (and counted); nothing here trusts the bytes. */
void mpls_node_input(mpls_node *node, const mpls_addr *from, const uint8_t *data, size_t size, uint64_t now_ms);
/* Timers: retries, heartbeats, keep-alives, expiry. Call it at least every 250 ms (once a frame is fine: it works by
 * the time passed, never by how often it is called). */
void mpls_node_update(mpls_node *node, uint64_t now_ms);
/* Client: change the list server (a setting changed). Drops the old session and the browser's server rows. */
int  mpls_node_set_server(mpls_node *node, const mpls_addr *server, const uint8_t *pk_or_null);

/* ---- client: hosting ---- */
/* info != NULL: this game is hosting; listed = 1 also puts it on the server's list (heartbeats every
 * heartbeat_interval_ms, at once when it changes, but not faster than the server allows). info NULL = stopped
 * (an unlisted host still answers getstatus from a player who has its address and key). players may be NULL. */
int  mpls_node_host(mpls_node *node, const mpls_server_info *info, const mpls_player *players, int player_count,
                    int listed);

/* ---- client: browsing (the menus' calls; all non-blocking, polled from the menu frame) ---- */
enum { MPLS_BROWSER_IDLE = 0, MPLS_BROWSER_LISTING, MPLS_BROWSER_PINGING, MPLS_BROWSER_DONE, MPLS_BROWSER_FAILED };
/* Starts a refresh: every page of the list for this game (protocol 0 = any; the server filters), then a status
 * query to each host (the ping). Rows from an earlier refresh stay until this one replaces them. */
int  mpls_node_browser_refresh(mpls_node *node, uint8_t game, uint32_t protocol, uint8_t filter);
void mpls_node_browser_cancel(mpls_node *node);
/* Status: MPLS_BROWSER_*; generation goes up whenever any row changes; reason is "" or a short text (failed). */
int  mpls_node_browser_state(const mpls_node *node, uint32_t *generation, const char **reason);
/* A snapshot of the rows: up to `most`, in the server's order. Returns how many. */
int  mpls_node_browser_list(const mpls_node *node, mpls_browser_entry *out, int most);
/* One host by address ("Direct connect" / favorites): asks it for status (and ping). host_pk NULL = learn it
 * (first use). The row appears like any other. */
int  mpls_node_browser_query(mpls_node *node, const mpls_addr *host, const uint8_t *host_pk);

/* ---- client: reaching a peer that can't be reached directly (the shared UDP layer's join uses these) ---- */
int  mpls_node_punch(mpls_node *node, const uint8_t peer_pk[MPLS_KEY_BYTES]);   /* -> on_punched */
int  mpls_node_relay_open(mpls_node *node, const uint8_t peer_pk[MPLS_KEY_BYTES]);   /* -> on_relay_open */
int  mpls_node_relay_send(mpls_node *node, uint32_t channel, const void *data, size_t size);
void mpls_node_relay_close(mpls_node *node, uint32_t channel);

/* ---- counters (F2 SERVERS tab, the server's log line) ---- */
typedef struct mpls_stats {
    uint64_t rx_packets, tx_packets, rx_bytes, tx_bytes;
    uint64_t dropped_malformed, dropped_auth, dropped_replay, dropped_rate, dropped_cookie, dropped_version;
    uint64_t handshakes, relayed_packets, relayed_bytes;
    uint64_t dropped_banned;         /* handshakes from a banned key (dropped silently, after authentication) */
    uint32_t sessions, listings, relay_channels;
} mpls_stats;
void mpls_node_stats(const mpls_node *node, mpls_stats *out);

/* ---- bans by key (operator only: nothing in the protocol can ban or unban) ----
 * A banned key's handshake is dropped silently after it authenticates (so a ban can't be probed with a forged
 * packet and a forged packet never costs a lookup), and its open sessions, listings and relay channels end at once.
 * On a game client the same table hides that host from the browser (a player's own block list). Keys are the
 * static X25519 public keys that the browser shows as host_pk (mpls_key_to_text). Bounded: max_bans entries. */
int  mpls_node_ban(mpls_node *node, const uint8_t pk[MPLS_KEY_BYTES]);     /* MPLS_OK (also if already), MPLS_EFULL */
int  mpls_node_unban(mpls_node *node, const uint8_t pk[MPLS_KEY_BYTES]);   /* MPLS_OK or MPLS_ENOTFOUND */
int  mpls_node_is_banned(const mpls_node *node, const uint8_t pk[MPLS_KEY_BYTES]);
void mpls_node_ban_clear(mpls_node *node);
int  mpls_node_ban_count(const mpls_node *node);
/* One line of a ban file: 1 = a key (64 hex digits, spaces/tabs around it allowed, then optionally "# comment"),
 * 0 = a line to skip (blank, '#' comment, short or not hex). Never reads past len. */
int  mpls_ban_line_parse(const char *line, size_t len, uint8_t pk[MPLS_KEY_BYTES]);

/* ---- the wire codec, exposed for tests and tools (PROTOCOL.md section 4) ---- */
enum {   /* outer packet types (plain header) */
    MPLS_PKT_HELLO = 0x01, MPLS_PKT_CHALLENGE = 0x02, MPLS_PKT_INIT = 0x03, MPLS_PKT_ACCEPT = 0x04,
    MPLS_PKT_PUNCH = 0x05, MPLS_PKT_VERSION = 0x06, MPLS_PKT_SEALED = 0x10
};
enum {   /* inner message types (inside a sealed packet) */
    MPLS_MSG_HEARTBEAT = 0x20, MPLS_MSG_HEARTBEAT_ACK = 0x21, MPLS_MSG_UNLIST = 0x22,
    MPLS_MSG_GETSERVERS = 0x30, MPLS_MSG_SERVERS = 0x31,
    MPLS_MSG_GETSTATUS = 0x38, MPLS_MSG_STATUS = 0x39,
    MPLS_MSG_PUNCH_REQUEST = 0x40, MPLS_MSG_INTRODUCE = 0x41,
    MPLS_MSG_RELAY_OPEN = 0x48, MPLS_MSG_RELAY_OPENED = 0x49, MPLS_MSG_RELAY_DATA = 0x4A, MPLS_MSG_RELAY_CLOSE = 0x4B,
    MPLS_MSG_KEEPALIVE = 0x50, MPLS_MSG_BYE = 0x51,
    MPLS_MSG_ERROR = 0x7F
};
enum {   /* MPLS_MSG_ERROR codes */
    MPLS_ERR_RATE = 1, MPLS_ERR_FULL = 2, MPLS_ERR_NOT_FOUND = 3, MPLS_ERR_BAD_REQUEST = 4, MPLS_ERR_NOT_HOSTING = 5,
    MPLS_ERR_FORBIDDEN = 6, MPLS_ERR_TOO_SOON = 7
};

#define MPLS_HEADER_BYTES 8u
#define MPLS_SEALED_OVERHEAD (MPLS_HEADER_BYTES + 4u + 8u + 16u)   /* header, receiver index, counter, tag */
#define MPLS_MAX_INNER (MPLS_MAX_DATAGRAM - MPLS_SEALED_OVERHEAD)    /* 1164 */

typedef struct mpls_header {
    uint8_t version, type, game, flags;
} mpls_header;
size_t mpls_header_encode(const mpls_header *h, uint8_t *out, size_t size);         /* 8 or 0 */
int    mpls_header_decode(const uint8_t *data, size_t size, mpls_header *out);      /* 1 = magic ok and 8 bytes */

typedef struct mpls_list_item {    /* one entry of a SERVERS page */
    mpls_addr addr;
    uint8_t pk[MPLS_KEY_BYTES];
    mpls_server_info info;
} mpls_list_item;

#define MPLS_SERVERS_MAX_ITEMS 24   /* a page holds at most this many (fewer when the text is long) */

typedef struct mpls_msg {          /* one decoded inner message */
    uint8_t type;
    union {
        struct { mpls_server_info info; } heartbeat;
        struct { uint32_t interval_ms, expiry_ms; } heartbeat_ack;
        struct { uint32_t request_id, protocol; uint8_t game, filter, has_cursor; uint8_t cursor[MPLS_KEY_BYTES]; } getservers;
        struct {
            uint32_t request_id, total; uint8_t more; uint8_t cursor[MPLS_KEY_BYTES]; uint8_t count;
            mpls_list_item item[MPLS_SERVERS_MAX_ITEMS];
        } servers;
        struct { uint32_t request_id; } getstatus;
        struct {
            uint32_t request_id; mpls_server_info info; uint8_t player_count; mpls_player player[MPLS_MAX_PLAYERS];
        } status;
        struct { uint8_t pk[MPLS_KEY_BYTES]; } punch_request;
        struct { mpls_addr peer; uint8_t pk[MPLS_KEY_BYTES]; uint8_t token[MPLS_TOKEN_BYTES]; } introduce;
        struct { uint8_t pk[MPLS_KEY_BYTES]; } relay_open;
        struct { uint32_t channel; uint8_t pk[MPLS_KEY_BYTES]; } relay_opened;
        struct { uint32_t channel; const uint8_t *data; size_t size; } relay_data;   /* data points into the input */
        struct { uint32_t channel; } relay_close;
        struct { uint16_t code; uint8_t about; } error;
    } u;
} mpls_msg;
/* Encode writes at most `size` bytes and returns the size, or 0 when it doesn't fit or a field is invalid. Text is
 * cleaned and cut on the way out. A SERVERS or STATUS message takes as many items/players as fit and sets the count.
 * Decode returns 1 for a valid message (out filled) and 0 for anything else: a short, long or malformed message,
 * bad UTF-8, a control character, a bad address family or count is refused whole. */
size_t mpls_msg_encode(const mpls_msg *msg, uint8_t *out, size_t size);
int    mpls_msg_decode(const uint8_t *data, size_t size, mpls_msg *out);
/* Untrusted text cleaned: valid UTF-8 only, no control (C0, DEL, C1) or invisible/direction characters, cut between
 * characters at max_bytes. Returns the bytes written; out is always terminated when out_size > 0. */
size_t mpls_clean_text(const char *in, size_t in_size, char *out, size_t out_size, size_t max_bytes);

#ifdef __cplusplus
}
#endif

#endif /* MPLS_H */
