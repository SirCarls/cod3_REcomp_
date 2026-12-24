/* mpls_node.c: MPLS sessions, the handshake, the list server's and relay's state, and the game client's hosting and
 * browsing (mpls.h; the protocol and its reasons: PROTOCOL.md; the attackers and the answers: THREAT-MODEL.md).
 *
 * Every incoming datagram goes through mpls_node_input, which does, in this order and before any work that costs
 * more than a hash: size bounds (<= MPLS_MAX_DATAGRAM), the header, the per-source rate limit, then the packet type's
 * own fixed layout. Nothing is ever answered with more bytes than it arrived with until the sender has proved it
 * owns its address (the cookie). Only authenticated, decrypted, replay-checked bytes reach the message decoder,
 * which decodes into fixed-size structs and refuses anything malformed whole. All tables have fixed sizes chosen at
 * creation; nothing grows with what arrives. No recursion; wire data is never used as a format string.
 *
 * Time: every timer is now_ms from the caller's monotonic clock. Nothing counts calls or frames.
 * [mp-listserver] 2026-12-14. Project code, MIT. */
#include "mpls/mpls.h"

#include <sodium.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <time.h>
#endif

/* ------------------------------------------------------------------------------------------------------------------
 * constants of the protocol (PROTOCOL.md section 5)
 * ---------------------------------------------------------------------------------------------------------------- */
enum {
    HELLO_BYTES = 96,              /* a HELLO is padded to this; every unauthenticated answer is smaller */
    CHALLENGE_BYTES = MPLS_HEADER_BYTES + 32 + 4 + 16 + 8,   /* 68 */
    INIT_FIXED = MPLS_HEADER_BYTES + 4 + 32 + 4 + 16 + 48,   /* 112, then the sealed first message */
    ACCEPT_FIXED = MPLS_HEADER_BYTES + 4 + 4 + 32,           /* 48, then the sealed answer */
    PUNCH_BYTES = MPLS_HEADER_BYTES + MPLS_TOKEN_BYTES + 16, /* 40 */
    VERSION_BYTES = MPLS_HEADER_BYTES + 2,
    TAG = 16,
    COOKIE_EPOCH_MS = 30000,       /* a cookie is good for this epoch and the one before: 30-60 s */
    SEALED_HEAD = MPLS_HEADER_BYTES + 4 + 8,
    INIT_PAYLOAD_MAX = 64,
    INIT_PKT_MAX = INIT_FIXED + INIT_PAYLOAD_MAX + TAG,
    ACCEPT_PKT_MAX = ACCEPT_FIXED + 16 + TAG,
    REPLAY_WORDS = 16              /* a 1024-packet replay window */
};

/* client timing (milliseconds) */
enum {
    HELLO_RETRY_MS = 600, HANDSHAKE_TRIES = 5,
    REQUEST_RETRY_MS = 1000, REQUEST_TRIES = 4,
    KEEPALIVE_MS = 15000, SERVER_SILENT_MS = 45000,
    PAGE_GAP_MS = 125,           /* 8 pages a second: under the server's 10 (30 packets/s, a page costs 3) */
    STATUS_RETRY_MS = 700, STATUS_TRIES = 4, STATUS_IN_FLIGHT = 32,
    PUNCH_SENDS = 4, PUNCH_GAP_MS = 250, PUNCH_WAIT_MS = 5000,
    RECONNECT_MIN_MS = 2000, RECONNECT_MAX_MS = 60000,
    HOST_SESSION_IDLE_MS = 15000,
    ROWS_PER_IP_FROM_LIST = 16,    /* a list naming one address many times can't aim our queries at it */
    PENDING_SLOTS = 8
};

enum { S_FREE = 0, S_HELLO, S_INIT, S_OPEN };
enum { P_RESPONDER = 0, P_SERVER, P_STATUS };
enum { ROW_FREE = 0, ROW_NEW, ROW_QUERYING, ROW_DONE, ROW_FAILED };

/* ------------------------------------------------------------------------------------------------------------------
 * tables
 * ---------------------------------------------------------------------------------------------------------------- */
typedef struct session {
    uint8_t state, initiator, purpose, listed;
    uint8_t peer_pk_known, game;
    uint32_t local_index, remote_index;
    mpls_addr peer;
    uint8_t peer_pk[32];          /* responder: the initiator's static key; initiator: the responder's */
    uint8_t e_pk[32], e_sk[32];   /* this side's ephemeral */
    uint8_t ce_pub[32];           /* responder: the initiator's ephemeral (finds a repeated INIT) */
    uint8_t ck[32];
    uint8_t tx[32], rx[32];
    uint64_t tx_ctr, rx_top;
    uint64_t rx_win[REPLAY_WORDS];
    uint8_t rx_any;
    uint64_t created_ms, last_rx_ms, last_tx_ms, next_try_ms, hello_ms;
    int tries;
    uint8_t echo[8];
    uint8_t init_pkt[INIT_PKT_MAX];
    size_t init_len;
    uint8_t init_payload[INIT_PAYLOAD_MAX];
    size_t init_payload_len;
    uint8_t accept_pkt[ACCEPT_PKT_MAX];
    size_t accept_len;
    int rtt_ms;
    int row;                      /* P_STATUS: the browser row it serves */
    uint32_t request_id;
    /* list server: this session's listing */
    mpls_server_info info;
    uint64_t heartbeat_ms;
    int ip_slot;
    uint32_t relay_count;
} session;

typedef struct ip_entry {         /* per source IP (/32, /64): rate bucket and counts */
    uint64_t key;                 /* 0 = free */
    uint64_t last_ms;
    uint32_t milli_tokens;
    uint16_t sessions, listings;
} ip_entry;

typedef struct map_slot {         /* an open-addressing index: keyed hash -> session slot */
    uint64_t key;
    int32_t value;                /* -1 = empty */
} map_slot;
typedef struct index_map {
    map_slot *slot;
    uint32_t mask;
} index_map;

typedef struct relay_channel {
    uint32_t id;                  /* 0 = free; low bits = this slot */
    int a, b;                     /* session slots */
    uint32_t a_index, b_index;    /* their local indexes when opened (a reused slot doesn't inherit it) */
    uint64_t last_ms;
    uint64_t a_tokens, b_tokens;  /* bytes allowed, refilled by time */
    uint64_t refill_ms;
} relay_channel;

typedef struct browser_row {
    uint8_t state, from_list, asked_punch, stale;
    int tries;
    uint64_t next_try_ms;
    int session;
    uint32_t request_id;
    mpls_browser_entry e;
} browser_row;

typedef struct pending_req {      /* punch or relay requests waiting for the server session */
    uint8_t used, type;
    uint8_t pk[32];
    int tries;
    uint64_t next_try_ms;
} pending_req;

typedef struct expected_punch {
    uint8_t used, sent, done;
    mpls_addr peer;
    uint8_t pk[32], token[MPLS_TOKEN_BYTES];
    uint64_t next_send_ms, until_ms;
} expected_punch;

typedef struct client_relay {
    uint32_t channel;
    uint8_t pk[32];
} client_relay;

struct mpls_node {
    mpls_node_config cfg;
    mpls_limits lim;
    mpls_stats stats;
    uint64_t now;

    session *s;
    int ns;
    index_map by_ephemeral;       /* responder: initiator ephemeral -> session */
    index_map by_key;             /* list server: static key -> newest session */
    ip_entry *ip;
    uint32_t ip_mask;
    uint8_t hash_key[crypto_shorthash_KEYBYTES];
    uint8_t cookie_secret[2][32];
    uint64_t cookie_epoch;
    uint64_t hs_window_ms;
    uint32_t hs_count;

    relay_channel *relay;
    int nrelay;

    uint8_t (*bans)[32];          /* sorted, max_bans entries at most (operator's ban list) */
    int nbans;

    /* client */
    int server_session;
    uint64_t server_retry_ms, server_backoff_ms;
    int server_error;
    int hosting, host_listed, host_dirty;
    mpls_server_info host_info;
    mpls_player host_players[MPLS_MAX_PLAYERS];
    int host_player_count;
    uint64_t hb_next_ms, hb_min_gap_ms;
    int hb_wait, hb_tries;
    uint32_t hb_interval_ms;

    browser_row *rows;
    int nrows;
    int browser_state, browser_error;
    uint32_t browser_gen;
    uint8_t browse_game, browse_filter;
    uint32_t browse_protocol, browse_req;
    uint8_t browse_cursor[32], browse_has_cursor;
    int browse_tries;
    uint64_t browse_next_ms;
    uint8_t server_is_global;

    pending_req pend[PENDING_SLOTS];
    expected_punch punch[PENDING_SLOTS];
    client_relay crelay[PENDING_SLOTS];
};

/* ------------------------------------------------------------------------------------------------------------------
 * small helpers
 * ---------------------------------------------------------------------------------------------------------------- */
static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24), p[1] = (uint8_t)(v >> 16), p[2] = (uint8_t)(v >> 8), p[3] = (uint8_t)v;
}
static uint32_t get32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}
static void put64(uint8_t *p, uint64_t v)
{
    put32(p, (uint32_t)(v >> 32));
    put32(p + 4, (uint32_t)v);
}
static uint64_t get64(const uint8_t *p)
{
    return ((uint64_t)get32(p) << 32) | get32(p + 4);
}

static void log_line(mpls_node *n, const char *line)   /* a fixed line: wire data never reaches a format */
{
    if (n->cfg.callbacks.on_log)
        n->cfg.callbacks.on_log(n->cfg.callbacks.user, line);
}

uint64_t mpls_now_ms(void)
{
#if defined(_WIN32)
    static LARGE_INTEGER freq;
    LARGE_INTEGER c;
    if (!freq.QuadPart)
        QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&c);
    return (uint64_t)(c.QuadPart / freq.QuadPart) * 1000u +
           (uint64_t)(c.QuadPart % freq.QuadPart) * 1000u / (uint64_t)freq.QuadPart;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)ts.tv_nsec / 1000000u;
#endif
}

int mpls_init(void)
{
    return sodium_init() < 0 ? MPLS_ECRYPTO : MPLS_OK;
}

void mpls_keypair_generate(mpls_keypair *out)
{
    randombytes_buf(out->sk, 32);
    crypto_scalarmult_base(out->pk, out->sk);
}

int mpls_keypair_from_secret(const uint8_t sk[32], mpls_keypair *out)
{
    memcpy(out->sk, sk, 32);
    return crypto_scalarmult_base(out->pk, out->sk) == 0 ? MPLS_OK : MPLS_EINVAL;
}

void mpls_limits_server_default(mpls_limits *l)
{
    memset(l, 0, sizeof *l);
    l->max_sessions = 16384;
    l->max_listings = 16384;
    l->max_listings_per_ip = 16;
    l->max_sessions_per_ip = 64;
    l->max_relay_channels = 4096;
    l->max_relay_channels_per_session = 4;
    l->relay_bytes_per_second = 64 * 1024;
    l->packets_per_second = 30;
    l->handshakes_per_second = 2000;
    l->heartbeat_interval_ms = 15000;
    l->heartbeat_min_interval_ms = 4000;
    l->listing_expiry_ms = 45000;
    l->session_idle_ms = 90000;
    l->relay_idle_ms = 30000;
    l->max_listings_per_key = 4;
    l->max_bans = 65536;
}

void mpls_limits_client_default(mpls_limits *l)
{
    mpls_limits_server_default(l);
    l->max_sessions = 256;
    l->max_listings = 0;
    l->max_sessions_per_ip = 16;
    l->max_relay_channels = 0;
    l->packets_per_second = 60;
    l->handshakes_per_second = 200;
    l->session_idle_ms = HOST_SESSION_IDLE_MS;
    l->max_bans = 4096;
}

/* Addresses a list from an internet server may name: no private, loopback, link-local, multicast, CGNAT or
 * reserved ones (so a hostile list can't aim this client at the player's own network). */
static int addr_is_global(const mpls_addr *a)
{
    const uint8_t *p = a->ip;
    if (a->family == 6) {
        static const uint8_t mapped[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF};
        static const uint8_t zero[16] = {0};
        if (!memcmp(p, mapped, 12)) {
            mpls_addr v4 = *a;
            v4.family = 4;
            memcpy(v4.ip, p + 12, 4);
            return addr_is_global(&v4);
        }
        if (!memcmp(p, zero, 15))
            return 0;   /* :: and ::1 */
        if (p[0] == 0xFF || (p[0] & 0xFE) == 0xFC || (p[0] == 0xFE && (p[1] & 0xC0) == 0x80))
            return 0;   /* multicast, unique local, link-local */
        if (p[0] == 0x20 && p[1] == 0x01 && p[2] == 0x0D && p[3] == 0xB8)
            return 0;   /* documentation */
        return 1;
    }
    if (a->family != 4)
        return 0;
    if (p[0] == 0 || p[0] == 10 || p[0] == 127 || p[0] >= 224)
        return 0;
    if ((p[0] == 172 && (p[1] & 0xF0) == 16) || (p[0] == 192 && p[1] == 168) || (p[0] == 169 && p[1] == 254))
        return 0;
    if (p[0] == 100 && (p[1] & 0xC0) == 64)
        return 0;
    return 1;
}

static uint64_t keyed_hash(const mpls_node *n, const void *data, size_t size)
{
    uint8_t h[crypto_shorthash_BYTES];
    uint64_t v;
    crypto_shorthash(h, (const unsigned char *)data, size, n->hash_key);
    v = get64(h);
    return v ? v : 1;   /* 0 marks a free slot */
}

/* The rate-limit key: IPv4 /32, IPv6 /64 (one home or VPS usually holds a whole /64). */
static uint64_t ip_key(const mpls_node *n, const mpls_addr *a)
{
    uint8_t b[9];
    b[0] = a->family;
    memcpy(b + 1, a->ip, 8);
    if (a->family == 4)
        memset(b + 5, 0, 4);
    return keyed_hash(n, b, sizeof b);
}

/* ---- index map (linear probing, backward-shift delete; keys are keyed hashes, so nobody can aim collisions) ---- */
static int map_init(index_map *m, int entries)
{
    uint32_t cap = 16, i;
    while (cap < (uint32_t)entries * 2u)
        cap <<= 1;
    m->slot = (map_slot *)malloc(cap * sizeof *m->slot);
    if (!m->slot)
        return 0;
    for (i = 0; i < cap; i++)
        m->slot[i].key = 0, m->slot[i].value = -1;
    m->mask = cap - 1;
    return 1;
}
static int map_get(const index_map *m, uint64_t key)
{
    uint32_t i = (uint32_t)key & m->mask;
    while (m->slot[i].value >= 0) {
        if (m->slot[i].key == key)
            return m->slot[i].value;
        i = (i + 1) & m->mask;
    }
    return -1;
}
static void map_put(index_map *m, uint64_t key, int value)
{
    uint32_t i = (uint32_t)key & m->mask;
    while (m->slot[i].value >= 0 && m->slot[i].key != key)
        i = (i + 1) & m->mask;
    m->slot[i].key = key;
    m->slot[i].value = value;
}
static void map_del(index_map *m, uint64_t key, int only_value)
{
    uint32_t i = (uint32_t)key & m->mask, j;
    while (m->slot[i].value >= 0 && m->slot[i].key != key)
        i = (i + 1) & m->mask;
    if (m->slot[i].value < 0 || (only_value >= 0 && m->slot[i].value != only_value))
        return;
    m->slot[i].value = -1;
    j = i;
    for (;;) {   /* shift back the entries that probed past the hole */
        uint32_t home;
        j = (j + 1) & m->mask;
        if (m->slot[j].value < 0)
            return;
        home = (uint32_t)m->slot[j].key & m->mask;
        if (((j - home) & m->mask) >= ((j - i) & m->mask)) {
            m->slot[i] = m->slot[j];
            m->slot[j].value = -1;
            i = j;
        }
    }
}

/* ---- per-IP entries: rate bucket (packets_per_second, burst 2 s) and session/listing counts ---- */
static ip_entry *ip_get(mpls_node *n, const mpls_addr *a, int create)
{
    uint64_t key = ip_key(n, a);
    uint32_t i = (uint32_t)key & n->ip_mask, probe;
    ip_entry *victim = NULL;
    for (probe = 0; probe < 32; probe++, i = (i + 1) & n->ip_mask) {
        ip_entry *e = &n->ip[i];
        if (e->key == key)
            return e;
        if (!create)
            continue;
        if (!e->key) {
            victim = e;
            break;
        }
        /* an idle entry with no sessions can be reused (it only held a rate bucket) */
        if (!e->sessions && !e->listings && n->now - e->last_ms > 10000 && (!victim || e->last_ms < victim->last_ms))
            victim = e;
    }
    if (!victim)
        return NULL;
    memset(victim, 0, sizeof *victim);
    victim->key = key;
    victim->last_ms = n->now;
    victim->milli_tokens = n->lim.packets_per_second * 2000u;
    return victim;
}

/* Spend `cost` packets from the source's bucket; 0 = over the limit (drop). */
static int rate_allow(mpls_node *n, const mpls_addr *from, uint32_t cost)
{
    ip_entry *e = ip_get(n, from, 1);
    uint64_t cap = (uint64_t)n->lim.packets_per_second * 2000u, t;
    if (!e)
        return 0;   /* the table is full of live sources: new ones wait */
    t = e->milli_tokens + (n->now - e->last_ms) * n->lim.packets_per_second;
    e->milli_tokens = (uint32_t)(t > cap ? cap : t);
    e->last_ms = n->now;
    if (e->milli_tokens < cost * 1000u)
        return 0;
    e->milli_tokens -= cost * 1000u;
    return 1;
}

/* All handshakes together (each costs X25519 work): at most handshakes_per_second in any one-second window. */
static int handshake_allow(mpls_node *n)
{
    if (n->now - n->hs_window_ms >= 1000) {
        n->hs_window_ms = n->now;
        n->hs_count = 0;
    }
    if (n->hs_count >= n->lim.handshakes_per_second)
        return 0;
    n->hs_count++;
    return 1;
}

/* ------------------------------------------------------------------------------------------------------------------
 * crypto (PROTOCOL.md section 3)
 * ---------------------------------------------------------------------------------------------------------------- */
static void kdf(uint8_t *out, size_t out_len, const char *label, const uint8_t *a, size_t al, const uint8_t *b,
                size_t bl, const uint8_t *c, size_t cl, const uint8_t *d, size_t dl)
{
    crypto_generichash_state st;
    crypto_generichash_init(&st, NULL, 0, out_len);
    crypto_generichash_update(&st, (const unsigned char *)label, strlen(label));
    if (al) crypto_generichash_update(&st, a, al);
    if (bl) crypto_generichash_update(&st, b, bl);
    if (cl) crypto_generichash_update(&st, c, cl);
    if (dl) crypto_generichash_update(&st, d, dl);
    crypto_generichash_final(&st, out, out_len);
}

static void nonce_for(uint8_t nonce[12], uint64_t ctr)
{
    memset(nonce, 0, 4);
    put64(nonce + 4, ctr);
}

static size_t aead_seal(uint8_t *out, const uint8_t *msg, size_t len, const uint8_t *ad, size_t adl,
                        uint64_t ctr, const uint8_t key[32])
{
    uint8_t nonce[12];
    unsigned long long clen = 0;
    nonce_for(nonce, ctr);
    crypto_aead_chacha20poly1305_ietf_encrypt(out, &clen, msg, len, ad, adl, NULL, nonce, key);
    return (size_t)clen;
}

static int aead_open(uint8_t *out, const uint8_t *ct, size_t len, const uint8_t *ad, size_t adl, uint64_t ctr,
                     const uint8_t key[32])
{
    uint8_t nonce[12];
    unsigned long long mlen = 0;
    if (len < TAG)
        return -1;
    nonce_for(nonce, ctr);
    if (crypto_aead_chacha20poly1305_ietf_decrypt(out, &mlen, NULL, ct, len, ad, adl, nonce, key) != 0)
        return -1;
    return (int)mlen;
}

/* Replay window: 1 = new (not seen and not too old). replay_mark after the tag checked. */
static int replay_check(const session *s, uint64_t ctr)
{
    uint64_t back;
    if (!s->rx_any || ctr > s->rx_top)
        return 1;
    back = s->rx_top - ctr;
    if (back >= REPLAY_WORDS * 64)
        return 0;
    return !(s->rx_win[back / 64] >> (back % 64) & 1);
}
static void replay_mark(session *s, uint64_t ctr)
{
    uint64_t back;
    if (!s->rx_any || ctr > s->rx_top) {
        uint64_t shift = s->rx_any ? ctr - s->rx_top : REPLAY_WORDS * 64;
        if (shift >= REPLAY_WORDS * 64) {
            memset(s->rx_win, 0, sizeof s->rx_win);
        } else {   /* move the window by `shift` bits */
            int w;
            uint64_t words = shift / 64, bits = shift % 64;
            for (w = REPLAY_WORDS - 1; w >= 0; w--) {
                uint64_t v = 0;
                if ((uint64_t)w >= words) {
                    v = s->rx_win[w - words] << bits;
                    if (bits && (uint64_t)w > words)
                        v |= s->rx_win[w - words - 1] >> (64 - bits);
                }
                s->rx_win[w] = v;
            }
        }
        s->rx_top = ctr;
        s->rx_any = 1;
    }
    back = s->rx_top - ctr;
    s->rx_win[back / 64] |= 1ull << (back % 64);
}

static void cookie_make(const mpls_node *n, uint64_t epoch, const mpls_addr *from, const uint8_t ce_pub[32],
                        uint8_t out[16])
{
    uint8_t in[8 + 1 + 16 + 2 + 32];
    put64(in, epoch);
    in[8] = from->family;
    memset(in + 9, 0, 16);
    memcpy(in + 9, from->ip, from->family == 4 ? 4 : 16);
    in[25] = (uint8_t)(from->port >> 8), in[26] = (uint8_t)from->port;
    memcpy(in + 27, ce_pub, 32);
    crypto_generichash(out, 16, in, sizeof in, n->cookie_secret[epoch & 1], 32);
}

static void cookie_rotate(mpls_node *n)
{
    uint64_t epoch = n->now / COOKIE_EPOCH_MS;
    if (epoch == n->cookie_epoch)
        return;
    if (epoch - n->cookie_epoch >= 2)
        randombytes_buf(n->cookie_secret[(epoch - 1) & 1], 32);
    randombytes_buf(n->cookie_secret[epoch & 1], 32);
    n->cookie_epoch = epoch;
}

/* ------------------------------------------------------------------------------------------------------------------
 * sessions
 * ---------------------------------------------------------------------------------------------------------------- */
static void send_raw(mpls_node *n, const mpls_addr *to, const uint8_t *d, size_t len)
{
    n->stats.tx_packets++;
    n->stats.tx_bytes += len;
    n->cfg.callbacks.send(n->cfg.callbacks.user, to, d, len);
}

static size_t header_into(const mpls_node *n, uint8_t type, uint8_t *out)
{
    mpls_header h;
    h.version = MPLS_VERSION;
    h.type = type;
    h.game = n->cfg.game;
    h.flags = 0;
    return mpls_header_encode(&h, out, MPLS_HEADER_BYTES);
}

/* The ban table: sorted keys, binary search (65536 bans: 16 compares). Fixed size, never grown. */
static int ban_find(const mpls_node *n, const uint8_t pk[32], int *insert_at)
{
    int lo = 0, hi = n->nbans;
    while (lo < hi) {
        int mid = lo + (hi - lo) / 2, c = memcmp(n->bans[mid], pk, 32);
        if (c == 0) {
            if (insert_at)
                *insert_at = mid;
            return 1;
        }
        if (c < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    if (insert_at)
        *insert_at = lo;
    return 0;
}

static session *session_at(mpls_node *n, int slot)
{
    return slot >= 0 && slot < n->ns && n->s[slot].state != S_FREE ? &n->s[slot] : NULL;
}

static int session_alloc(mpls_node *n, const mpls_addr *peer)
{
    int i;
    for (i = 0; i < n->ns; i++) {
        if (n->s[i].state == S_FREE) {
            session *s = &n->s[i];
            uint32_t tag;
            memset(s, 0, sizeof *s);
            randombytes_buf(&tag, sizeof tag);
            /* index: the slot in the low 20 bits, random above, so a stale or guessed index doesn't match */
            s->local_index = (tag & 0xFFF00000u) | (uint32_t)i;
            s->peer = *peer;
            s->created_ms = s->last_rx_ms = s->last_tx_ms = n->now;
            s->row = -1;
            s->ip_slot = -1;
            n->stats.sessions++;
            return i;
        }
    }
    return -1;
}

static void relay_close_channel(mpls_node *n, relay_channel *c, int notify_slot_skip);

static void session_free(mpls_node *n, int slot)
{
    session *s = session_at(n, slot);
    int i;
    if (!s)
        return;
    if (!s->initiator) {
        map_del(&n->by_ephemeral, keyed_hash(n, s->ce_pub, 32), slot);
        if (n->cfg.roles & MPLS_ROLE_MASTER)
            map_del(&n->by_key, keyed_hash(n, s->peer_pk, 32), slot);
        if (s->ip_slot >= 0) {
            ip_entry *e = &n->ip[s->ip_slot];
            if (e->sessions)
                e->sessions--;
            if (s->listed && e->listings)
                e->listings--;
        }
        if (s->listed && n->stats.listings)
            n->stats.listings--;
        for (i = 0; s->relay_count && i < n->nrelay; i++)
            if (n->relay[i].id && (n->relay[i].a == slot || n->relay[i].b == slot))
                relay_close_channel(n, &n->relay[i], slot);
    }
    if (slot == n->server_session)
        n->server_session = -1;
    sodium_memzero(s, sizeof *s);
    s->state = S_FREE;
    if (n->stats.sessions)
        n->stats.sessions--;
}

/* Seal one inner message to an open session. */
static void session_send(mpls_node *n, session *s, const uint8_t *inner, size_t len)
{
    uint8_t pkt[MPLS_MAX_DATAGRAM];
    if (s->state != S_OPEN || len == 0 || len > MPLS_MAX_INNER)
        return;
    header_into(n, MPLS_PKT_SEALED, pkt);
    put32(pkt + 8, s->remote_index);
    put64(pkt + 12, s->tx_ctr);
    aead_seal(pkt + SEALED_HEAD, inner, len, pkt, SEALED_HEAD, s->tx_ctr, s->tx);
    s->tx_ctr++;
    s->last_tx_ms = n->now;
    send_raw(n, &s->peer, pkt, SEALED_HEAD + len + TAG);
}

static void session_send_msg(mpls_node *n, session *s, const mpls_msg *m)
{
    uint8_t inner[MPLS_MAX_INNER];
    size_t len = mpls_msg_encode(m, inner, sizeof inner);
    if (len)
        session_send(n, s, inner, len);
}

static void send_error(mpls_node *n, session *s, uint16_t code, uint8_t about)
{
    mpls_msg m;
    memset(&m, 0, sizeof m);
    m.type = MPLS_MSG_ERROR;
    m.u.error.code = code;
    m.u.error.about = about;
    session_send_msg(n, s, &m);
}

/* ---- initiator side ---- */
static void initiator_send_hello(mpls_node *n, session *s)
{
    uint8_t pkt[HELLO_BYTES];
    memset(pkt, 0, sizeof pkt);
    header_into(n, MPLS_PKT_HELLO, pkt);
    memcpy(pkt + 8, s->e_pk, 32);
    randombytes_buf(s->echo, 8);   /* fresh for each try: the answer tells which try it was (the ping) */
    memcpy(pkt + 40, s->echo, 8);
    s->hello_ms = n->now;
    s->last_tx_ms = n->now;
    send_raw(n, &s->peer, pkt, sizeof pkt);
}

static int initiator_start(mpls_node *n, int purpose, const mpls_addr *peer, const uint8_t *peer_pk,
                           const uint8_t *payload, size_t payload_len)
{
    int slot;
    session *s;
    if (payload_len > INIT_PAYLOAD_MAX)
        return -1;
    slot = session_alloc(n, peer);
    if (slot < 0)
        return -1;
    s = &n->s[slot];
    s->initiator = 1;
    s->purpose = (uint8_t)purpose;
    s->state = S_HELLO;
    if (peer_pk) {
        memcpy(s->peer_pk, peer_pk, 32);
        s->peer_pk_known = 1;
    }
    randombytes_buf(s->e_sk, 32);
    crypto_scalarmult_base(s->e_pk, s->e_sk);
    memcpy(s->init_payload, payload, payload_len);
    s->init_payload_len = payload_len;
    s->tries = 1;
    s->next_try_ms = n->now + HELLO_RETRY_MS;
    s->rtt_ms = -1;
    initiator_send_hello(n, s);
    return slot;
}

static void client_server_failed(mpls_node *n, int error);
static void row_failed(mpls_node *n, int row);

static void on_challenge(mpls_node *n, const mpls_addr *from, const uint8_t *d, size_t len)
{
    int i;
    session *s = NULL;
    uint8_t dh1[32], dh2[32], k1[32], ki[32];
    const uint8_t *ss_pub = d + 8, *echo = d + 8 + 32 + 4 + 16;
    uint8_t *p;

    if (len != CHALLENGE_BYTES || !(n->cfg.roles & MPLS_ROLE_CLIENT)) {
        n->stats.dropped_malformed++;
        return;
    }
    for (i = 0; i < n->ns; i++)
        if (n->s[i].state == S_HELLO && n->s[i].initiator && mpls_addr_equal(&n->s[i].peer, from) &&
            !sodium_memcmp(n->s[i].echo, echo, 8)) {
            s = &n->s[i];
            break;
        }
    if (!s) {   /* not asked for (spoofed, or an old try): ignored */
        n->stats.dropped_cookie++;
        return;
    }
    if (s->peer_pk_known && sodium_memcmp(s->peer_pk, ss_pub, 32)) {
        if (s->purpose == P_SERVER) {
            log_line(n, "mpls: the list server answered with a different key than the one pinned");
            session_free(n, i);
            client_server_failed(n, MPLS_EKEY);
        } else {
            int row = s->row;
            session_free(n, i);
            if (row >= 0)
                row_failed(n, row);
        }
        return;
    }
    if (s->purpose != P_SERVER && n->nbans && ban_find(n, ss_pub, NULL)) {
        int row = s->row;   /* a host learned by address turned out to be on this player's block list */
        session_free(n, i);
        if (row >= 0 && n->rows && n->rows[row].state != ROW_FREE) {
            n->rows[row].state = ROW_FREE;
            n->rows[row].session = -1;
            n->browser_gen++;
        }
        n->stats.dropped_banned++;
        return;
    }
    if (crypto_scalarmult(dh1, s->e_sk, ss_pub) != 0 || crypto_scalarmult(dh2, n->cfg.identity.sk, ss_pub) != 0) {
        n->stats.dropped_auth++;
        return;
    }
    if (!s->peer_pk_known) {   /* trust on first use; the owner of the setting is told */
        memcpy(s->peer_pk, ss_pub, 32);
        s->peer_pk_known = 1;
        if (s->purpose == P_SERVER) {
            memcpy(n->cfg.server_pk, ss_pub, 32);
            n->cfg.server_pk_known = 1;
            if (n->cfg.callbacks.on_server_key)
                n->cfg.callbacks.on_server_key(n->cfg.callbacks.user, from, ss_pub);
        }
    }
    s->rtt_ms = (int)(n->now - s->hello_ms);
    kdf(k1, 32, "MPLS1 k1", dh1, 32, s->e_pk, 32, ss_pub, 32, NULL, 0);
    kdf(s->ck, 32, "MPLS1 ck", k1, 32, dh2, 32, n->cfg.identity.pk, 32, NULL, 0);
    kdf(ki, 32, "MPLS1 ki", s->ck, 32, NULL, 0, NULL, 0, NULL, 0);

    p = s->init_pkt;
    header_into(n, MPLS_PKT_INIT, p);
    put32(p + 8, s->local_index);
    memcpy(p + 12, s->e_pk, 32);
    memcpy(p + 44, d + 8 + 32, 4 + 16);   /* epoch and cookie, as given */
    aead_seal(p + 64, n->cfg.identity.pk, 32, p, 64, 0, k1);
    s->init_len = INIT_FIXED + aead_seal(p + INIT_FIXED, s->init_payload, s->init_payload_len, p, INIT_FIXED, 0, ki);
    sodium_memzero(dh1, 32), sodium_memzero(dh2, 32), sodium_memzero(k1, 32), sodium_memzero(ki, 32);
    s->state = S_INIT;
    s->tries = 1;
    s->next_try_ms = n->now + HELLO_RETRY_MS;
    s->last_tx_ms = n->now;
    send_raw(n, &s->peer, s->init_pkt, s->init_len);
}

static void client_on_open(mpls_node *n, int slot);
static void dispatch(mpls_node *n, int slot, const mpls_header *h, const uint8_t *inner, size_t len);

static void on_accept(mpls_node *n, const mpls_addr *from, const uint8_t *d, size_t len)
{
    uint32_t idx;
    int slot;
    session *s;
    uint8_t dh3[32], dh4[32], fin[64], inner[16];
    int mlen;

    if (len < ACCEPT_FIXED + TAG + 1 || len > ACCEPT_PKT_MAX) {
        n->stats.dropped_malformed++;
        return;
    }
    idx = get32(d + 8);
    slot = (int)(idx & 0xFFFFFu);
    s = session_at(n, slot);
    if (!s || s->local_index != idx || s->state != S_INIT || !s->initiator || !mpls_addr_equal(&s->peer, from)) {
        n->stats.dropped_auth++;
        return;
    }
    if (crypto_scalarmult(dh3, s->e_sk, d + 16) != 0 || crypto_scalarmult(dh4, n->cfg.identity.sk, d + 16) != 0) {
        n->stats.dropped_auth++;
        return;
    }
    kdf(fin, 64, "MPLS1 fin", s->ck, 32, dh3, 32, dh4, 32, d + 16, 32);
    mlen = aead_open(inner, d + ACCEPT_FIXED, len - ACCEPT_FIXED, d, ACCEPT_FIXED, 0, fin + 32);
    if (mlen < 1) {
        n->stats.dropped_auth++;
        sodium_memzero(fin, 64);
        return;
    }
    memcpy(s->tx, fin, 32);
    memcpy(s->rx, fin + 32, 32);
    sodium_memzero(fin, 64), sodium_memzero(dh3, 32), sodium_memzero(dh4, 32);
    sodium_memzero(s->e_sk, 32);
    s->remote_index = get32(d + 12);
    s->state = S_OPEN;
    s->tx_ctr = 0;
    replay_mark(s, 0);
    s->last_rx_ms = n->now;
    n->stats.handshakes++;
    client_on_open(n, slot);
}

/* ---- responder side ---- */
static void on_hello(mpls_node *n, const mpls_addr *from, const mpls_header *h, const uint8_t *d, size_t len)
{
    uint8_t pkt[CHALLENGE_BYTES];
    uint64_t epoch = n->now / COOKIE_EPOCH_MS;

    if (len != HELLO_BYTES) {   /* exactly padded: an answer can never be bigger than what was sent */
        n->stats.dropped_malformed++;
        return;
    }
    if (h->version != MPLS_VERSION) {
        uint8_t v[VERSION_BYTES];
        mpls_header vh = {MPLS_VERSION, MPLS_PKT_VERSION, h->game, 0};
        mpls_header_encode(&vh, v, sizeof v);
        v[8] = MPLS_VERSION, v[9] = MPLS_VERSION;   /* the oldest and newest this side speaks */
        n->stats.dropped_version++;
        send_raw(n, from, v, sizeof v);
        return;
    }
    if (!(n->cfg.roles & (MPLS_ROLE_MASTER | MPLS_ROLE_RELAY)) && !n->hosting) {
        return;   /* a game that isn't hosting answers nobody */
    }
    header_into(n, MPLS_PKT_CHALLENGE, pkt);
    memcpy(pkt + 8, n->cfg.identity.pk, 32);
    put32(pkt + 40, (uint32_t)epoch);
    cookie_make(n, epoch, from, d + 8, pkt + 44);
    memcpy(pkt + 60, d + 40, 8);
    send_raw(n, from, pkt, sizeof pkt);
}

static void on_init(mpls_node *n, const mpls_addr *from, const mpls_header *h, const uint8_t *d, size_t len)
{
    uint64_t epoch_now = n->now / COOKIE_EPOCH_MS, epoch;
    uint8_t cookie[16], dh1[32], dh2[32], dh3[32], dh4[32], k1[32], ki[32], fin[64];
    uint8_t cs_pub[32], first[INIT_PAYLOAD_MAX];
    const uint8_t *ce_pub = d + 12;
    int slot, existing, mlen;
    session *s;
    ip_entry *ipe;
    mpls_msg ack;
    uint8_t ack_inner[16];
    size_t ack_len;

    if (len < INIT_FIXED + TAG + 1 || len > INIT_PKT_MAX || h->version != MPLS_VERSION) {
        n->stats.dropped_malformed++;
        return;
    }
    epoch = get32(d + 44);
    if (epoch != (uint32_t)epoch_now && epoch != (uint32_t)(epoch_now - 1)) {
        n->stats.dropped_cookie++;
        return;
    }
    epoch = (epoch == (uint32_t)epoch_now) ? epoch_now : epoch_now - 1;
    cookie_make(n, epoch, from, ce_pub, cookie);
    if (sodium_memcmp(cookie, d + 48, 16)) {
        n->stats.dropped_cookie++;
        return;
    }
    /* the sender owns its address from here on */
    existing = map_get(&n->by_ephemeral, keyed_hash(n, ce_pub, 32));
    if (existing >= 0) {
        session *e = session_at(n, existing);
        if (e && !e->initiator && !sodium_memcmp(e->ce_pub, ce_pub, 32) && mpls_addr_equal(&e->peer, from)) {
            send_raw(n, from, e->accept_pkt, e->accept_len);   /* our ACCEPT was lost: the same bytes again */
            return;
        }
        n->stats.dropped_replay++;
        return;
    }
    if (!handshake_allow(n)) {
        n->stats.dropped_rate++;
        return;
    }
    if (crypto_scalarmult(dh1, n->cfg.identity.sk, ce_pub) != 0) {
        n->stats.dropped_auth++;
        return;
    }
    kdf(k1, 32, "MPLS1 k1", dh1, 32, ce_pub, 32, n->cfg.identity.pk, 32, NULL, 0);
    if (aead_open(cs_pub, d + 64, 48, d, 64, 0, k1) != 32 || crypto_scalarmult(dh2, n->cfg.identity.sk, cs_pub)) {
        n->stats.dropped_auth++;
        return;
    }
    kdf(ki, 32, "MPLS1 ck", k1, 32, dh2, 32, cs_pub, 32, NULL, 0);   /* ki holds ck for a moment */
    {
        uint8_t ck[32];
        memcpy(ck, ki, 32);
        kdf(ki, 32, "MPLS1 ki", ck, 32, NULL, 0, NULL, 0, NULL, 0);
        mlen = aead_open(first, d + INIT_FIXED, len - INIT_FIXED, d, INIT_FIXED, 0, ki);
        if (mlen < 1) {
            n->stats.dropped_auth++;
            return;
        }
        /* a ban is checked only now, once the key has proven itself: a forged packet can't probe it, and the
         * banned key gets no answer at all (no ACCEPT, no error) */
        if (n->nbans && ban_find(n, cs_pub, NULL)) {
            n->stats.dropped_banned++;
            sodium_memzero(ck, 32);
            return;
        }
        ipe = ip_get(n, from, 1);
        if (!ipe || ipe->sessions >= (uint32_t)n->lim.max_sessions_per_ip) {
            n->stats.dropped_rate++;
            return;
        }
        slot = session_alloc(n, from);
        if (slot < 0) {
            n->stats.dropped_rate++;
            return;
        }
        s = &n->s[slot];
        memcpy(s->ck, ck, 32);
        sodium_memzero(ck, 32);
    }
    s->ip_slot = (int)(ipe - n->ip);
    ipe->sessions++;
    s->game = h->game;
    memcpy(s->peer_pk, cs_pub, 32);
    s->peer_pk_known = 1;
    memcpy(s->ce_pub, ce_pub, 32);
    s->remote_index = get32(d + 8);
    randombytes_buf(s->e_sk, 32);
    crypto_scalarmult_base(s->e_pk, s->e_sk);
    if (crypto_scalarmult(dh3, s->e_sk, ce_pub) || crypto_scalarmult(dh4, s->e_sk, cs_pub)) {
        session_free(n, slot);
        n->stats.dropped_auth++;
        return;
    }
    kdf(fin, 64, "MPLS1 fin", s->ck, 32, dh3, 32, dh4, 32, s->e_pk, 32);
    memcpy(s->rx, fin, 32);        /* initiator to responder */
    memcpy(s->tx, fin + 32, 32);
    sodium_memzero(s->e_sk, 32);
    sodium_memzero(fin, 64), sodium_memzero(dh1, 32), sodium_memzero(dh2, 32), sodium_memzero(dh3, 32);
    sodium_memzero(dh4, 32), sodium_memzero(k1, 32), sodium_memzero(ki, 32);
    map_put(&n->by_ephemeral, keyed_hash(n, ce_pub, 32), slot);
    if (n->cfg.roles & MPLS_ROLE_MASTER)
        map_put(&n->by_key, keyed_hash(n, cs_pub, 32), slot);   /* the newest session of that key */

    memset(&ack, 0, sizeof ack);
    ack.type = MPLS_MSG_KEEPALIVE;
    ack_len = mpls_msg_encode(&ack, ack_inner, sizeof ack_inner);
    header_into(n, MPLS_PKT_ACCEPT, s->accept_pkt);
    put32(s->accept_pkt + 8, s->remote_index);
    put32(s->accept_pkt + 12, s->local_index);
    memcpy(s->accept_pkt + 16, s->e_pk, 32);
    s->accept_len = ACCEPT_FIXED + aead_seal(s->accept_pkt + ACCEPT_FIXED, ack_inner, ack_len, s->accept_pkt,
                                             ACCEPT_FIXED, 0, s->tx);
    s->tx_ctr = 1;   /* our counter 0 was the ACCEPT's answer (the INIT's own message was under another key) */
    s->state = S_OPEN;
    n->stats.handshakes++;
    send_raw(n, from, s->accept_pkt, s->accept_len);
    dispatch(n, slot, h, first, (size_t)mlen);
}

static void on_sealed(mpls_node *n, const mpls_addr *from, const mpls_header *h, const uint8_t *d, size_t len)
{
    uint32_t idx;
    uint64_t ctr;
    int slot, mlen;
    session *s;
    uint8_t inner[MPLS_MAX_INNER];

    if (len < SEALED_HEAD + TAG + 1 || h->version != MPLS_VERSION) {
        n->stats.dropped_malformed++;
        return;
    }
    idx = get32(d + 8);
    ctr = get64(d + 12);
    slot = (int)(idx & 0xFFFFFu);
    s = session_at(n, slot);
    if (!s || s->local_index != idx || s->state != S_OPEN || !mpls_addr_equal(&s->peer, from)) {
        n->stats.dropped_auth++;
        return;
    }
    if (!replay_check(s, ctr)) {
        n->stats.dropped_replay++;
        return;
    }
    mlen = aead_open(inner, d + SEALED_HEAD, len - SEALED_HEAD, d, SEALED_HEAD, ctr, s->rx);
    if (mlen < 1) {
        n->stats.dropped_auth++;
        return;
    }
    replay_mark(s, ctr);
    s->last_rx_ms = n->now;
    dispatch(n, slot, h, inner, (size_t)mlen);
}

/* ------------------------------------------------------------------------------------------------------------------
 * the list server and relay (responder sessions on a node with MPLS_ROLE_MASTER / MPLS_ROLE_RELAY)
 * ---------------------------------------------------------------------------------------------------------------- */
static void unlist(mpls_node *n, session *s)
{
    if (!s->listed)
        return;
    s->listed = 0;
    if (n->stats.listings)
        n->stats.listings--;
    if (s->ip_slot >= 0 && n->ip[s->ip_slot].listings)
        n->ip[s->ip_slot].listings--;
}

static int listing_matches(const session *s, uint8_t game, uint32_t protocol, uint8_t filter)
{
    const mpls_server_info *i = &s->info;
    if (s->state != S_OPEN || !s->listed || s->game != game)
        return 0;
    if (protocol && i->protocol != protocol)
        return 0;
    if ((filter & MPLS_FILTER_HIDE_FULL) && i->players >= i->max_players)
        return 0;
    if ((filter & MPLS_FILTER_HIDE_EMPTY) && i->players == 0)
        return 0;
    if ((filter & MPLS_FILTER_HIDE_PASSWORD) && (i->flags & MPLS_SERVER_PASSWORD))
        return 0;
    return 1;
}

/* One page: listings ordered by their key (stable while others come and go), those after the cursor. */
static void master_getservers(mpls_node *n, session *s, const mpls_msg *q)
{
    mpls_msg r;   /* about 7 KB on the stack: no static, so nodes on different threads never share it */
    int order[MPLS_SERVERS_MAX_ITEMS], count = 0, i, j;
    uint32_t total = 0, after = 0;

    memset(&r, 0, sizeof r);
    r.type = MPLS_MSG_SERVERS;
    r.u.servers.request_id = q->u.getservers.request_id;
    for (i = 0; i < n->ns; i++) {
        const session *e = &n->s[i];
        if (!listing_matches(e, q->u.getservers.game, q->u.getservers.protocol, q->u.getservers.filter))
            continue;
        total++;
        if (q->u.getservers.has_cursor && memcmp(e->peer_pk, q->u.getservers.cursor, 32) <= 0)
            continue;
        after++;
        /* keep the smallest keys: insertion into a short sorted list */
        for (j = count; j > 0 && memcmp(n->s[order[j - 1]].peer_pk, e->peer_pk, 32) > 0; j--)
            if (j < MPLS_SERVERS_MAX_ITEMS)
                order[j] = order[j - 1];
        if (j < MPLS_SERVERS_MAX_ITEMS) {
            order[j] = i;
            if (count < MPLS_SERVERS_MAX_ITEMS)
                count++;
        }
    }
    for (i = 0; i < count; i++) {
        const session *e = &n->s[order[i]];
        r.u.servers.item[i].addr = e->peer;
        memcpy(r.u.servers.item[i].pk, e->peer_pk, 32);
        r.u.servers.item[i].info = e->info;
    }
    r.u.servers.count = (uint8_t)count;
    r.u.servers.total = total;
    {
        uint8_t inner[MPLS_MAX_INNER];
        size_t len = mpls_msg_encode(&r, inner, sizeof inner);
        mpls_msg check;
        /* the encoder took as many as fit: the page ends at the last one it took */
        if (!len || !mpls_msg_decode(inner, len, &check))
            return;
        if (check.u.servers.count > 0) {
            memcpy(inner + 1 + 4 + 4 + 1, n->s[order[check.u.servers.count - 1]].peer_pk, 32);
            inner[1 + 4 + 4] = (uint8_t)(after > check.u.servers.count);   /* more after this page */
        }
        session_send(n, s, inner, len);
    }
}

static int find_by_key(mpls_node *n, const uint8_t pk[32])
{
    int slot = map_get(&n->by_key, keyed_hash(n, pk, 32));
    session *t = session_at(n, slot);
    if (!t || t->initiator || t->state != S_OPEN || sodium_memcmp(t->peer_pk, pk, 32))
        return -1;
    return slot;
}

static void master_introduce(mpls_node *n, int slot, const mpls_msg *q)
{
    session *a = &n->s[slot], *b;
    int bs = find_by_key(n, q->u.punch_request.pk);
    mpls_msg m;
    if (bs < 0 || bs == slot) {
        send_error(n, a, MPLS_ERR_NOT_FOUND, MPLS_MSG_PUNCH_REQUEST);
        return;
    }
    b = &n->s[bs];
    if (!b->listed) {   /* only a listed host can be introduced to strangers */
        send_error(n, a, MPLS_ERR_FORBIDDEN, MPLS_MSG_PUNCH_REQUEST);
        return;
    }
    memset(&m, 0, sizeof m);
    m.type = MPLS_MSG_INTRODUCE;
    randombytes_buf(m.u.introduce.token, MPLS_TOKEN_BYTES);
    m.u.introduce.peer = b->peer;
    memcpy(m.u.introduce.pk, b->peer_pk, 32);
    session_send_msg(n, a, &m);
    m.u.introduce.peer = a->peer;
    memcpy(m.u.introduce.pk, a->peer_pk, 32);
    session_send_msg(n, b, &m);
}

static relay_channel *relay_find(mpls_node *n, uint32_t id)
{
    relay_channel *c;
    if (!n->nrelay || !id)
        return NULL;
    c = &n->relay[id % (uint32_t)n->nrelay];
    return c->id == id ? c : NULL;
}

static void relay_close_channel(mpls_node *n, relay_channel *c, int skip_slot)
{
    mpls_msg m;
    int k;
    memset(&m, 0, sizeof m);
    m.type = MPLS_MSG_RELAY_CLOSE;
    m.u.relay_close.channel = c->id;
    for (k = 0; k < 2; k++) {
        int slot = k ? c->b : c->a;
        uint32_t idx = k ? c->b_index : c->a_index;
        session *s = session_at(n, slot);
        if (s && s->local_index == idx) {
            if (s->relay_count)
                s->relay_count--;
            if (slot != skip_slot)
                session_send_msg(n, s, &m);
        }
    }
    memset(c, 0, sizeof *c);
    if (n->stats.relay_channels)
        n->stats.relay_channels--;
}

static void relay_open(mpls_node *n, int slot, const mpls_msg *q)
{
    session *a = &n->s[slot], *b;
    int bs = find_by_key(n, q->u.relay_open.pk), i;
    relay_channel *c = NULL;
    mpls_msg m;
    if (!(n->cfg.roles & MPLS_ROLE_RELAY)) {
        send_error(n, a, MPLS_ERR_FORBIDDEN, MPLS_MSG_RELAY_OPEN);
        return;
    }
    if (bs < 0 || bs == slot) {
        send_error(n, a, MPLS_ERR_NOT_FOUND, MPLS_MSG_RELAY_OPEN);
        return;
    }
    b = &n->s[bs];
    if (!b->listed) {
        send_error(n, a, MPLS_ERR_FORBIDDEN, MPLS_MSG_RELAY_OPEN);
        return;
    }
    /* the same pair again (a lost RELAY_OPENED): the same channel */
    for (i = 0; i < n->nrelay; i++) {
        relay_channel *e = &n->relay[i];
        if (e->id && e->a == slot && e->b == bs && e->a_index == a->local_index && e->b_index == b->local_index) {
            c = e;
            break;
        }
    }
    if (!c) {
        if (a->relay_count >= (uint32_t)n->lim.max_relay_channels_per_session ||
            b->relay_count >= (uint32_t)n->lim.max_relay_channels_per_session) {
            send_error(n, a, MPLS_ERR_FULL, MPLS_MSG_RELAY_OPEN);
            return;
        }
        for (i = 0; i < n->nrelay; i++)
            if (!n->relay[i].id) {
                c = &n->relay[i];
                break;
            }
        if (!c) {
            send_error(n, a, MPLS_ERR_FULL, MPLS_MSG_RELAY_OPEN);
            return;
        }
        {
            uint32_t r, k = (uint32_t)(c - n->relay);
            do {   /* id = slot + a random multiple of the table size: ids are unguessable but O(1) to find */
                randombytes_buf(&r, sizeof r);
                r = (r / (uint32_t)n->nrelay) * (uint32_t)n->nrelay + k;
            } while (!r);
            c->id = r;
        }
        c->a = slot, c->b = bs;
        c->a_index = a->local_index, c->b_index = b->local_index;
        c->a_tokens = c->b_tokens = n->lim.relay_bytes_per_second;
        c->refill_ms = c->last_ms = n->now;
        a->relay_count++, b->relay_count++;
        n->stats.relay_channels++;
    }
    memset(&m, 0, sizeof m);
    m.type = MPLS_MSG_RELAY_OPENED;
    m.u.relay_opened.channel = c->id;
    memcpy(m.u.relay_opened.pk, b->peer_pk, 32);
    session_send_msg(n, a, &m);
    memcpy(m.u.relay_opened.pk, a->peer_pk, 32);
    session_send_msg(n, b, &m);
}

static void relay_data(mpls_node *n, int slot, const mpls_msg *q)
{
    relay_channel *c = relay_find(n, q->u.relay_data.channel);
    session *from = &n->s[slot], *to;
    uint64_t *tokens;
    uint64_t cap = (uint64_t)n->lim.relay_bytes_per_second * 2u, add;
    if (!c)
        return;
    if (c->a == slot && c->a_index == from->local_index)
        to = session_at(n, c->b), tokens = &c->a_tokens;
    else if (c->b == slot && c->b_index == from->local_index)
        to = session_at(n, c->a), tokens = &c->b_tokens;
    else
        return;   /* not a member: nothing, not even an error */
    if (!to)
        return;
    add = (n->now - c->refill_ms) * n->lim.relay_bytes_per_second / 1000u;
    if (add) {
        c->a_tokens = c->a_tokens + add > cap ? cap : c->a_tokens + add;
        c->b_tokens = c->b_tokens + add > cap ? cap : c->b_tokens + add;
        c->refill_ms = n->now;
    }
    if (*tokens < q->u.relay_data.size) {
        n->stats.dropped_rate++;
        return;
    }
    *tokens -= q->u.relay_data.size;
    c->last_ms = n->now;
    session_send_msg(n, to, q);
    n->stats.relayed_packets++;
    n->stats.relayed_bytes += q->u.relay_data.size;
}

static void master_heartbeat(mpls_node *n, session *s, const mpls_msg *q)
{
    mpls_msg ack;
    if (s->game == MPLS_GAME_ANY || s->game >= MPLS_GAME_COUNT) {
        send_error(n, s, MPLS_ERR_BAD_REQUEST, MPLS_MSG_HEARTBEAT);
        return;
    }
    if (s->listed && n->now - s->heartbeat_ms < n->lim.heartbeat_min_interval_ms) {
        send_error(n, s, MPLS_ERR_TOO_SOON, MPLS_MSG_HEARTBEAT);
        return;
    }
    if (!s->listed) {
        ip_entry *e = s->ip_slot >= 0 ? &n->ip[s->ip_slot] : NULL;
        int i, same_key = 0;
        /* one listing per (key, game): a newer session of the same key replaces the older one (a restarted game,
         * a new address); and at most max_listings_per_key games per key */
        for (i = 0; i < n->ns; i++) {
            session *o = &n->s[i];
            if (o == s || !o->listed || o->initiator || sodium_memcmp(o->peer_pk, s->peer_pk, 32))
                continue;
            if (o->game == s->game)
                unlist(n, o);
            else
                same_key++;
        }
        if (!e || e->listings >= (uint32_t)n->lim.max_listings_per_ip ||
            n->stats.listings >= (uint32_t)n->lim.max_listings || same_key >= n->lim.max_listings_per_key) {
            send_error(n, s, MPLS_ERR_FULL, MPLS_MSG_HEARTBEAT);
            return;
        }
        e->listings++;
        n->stats.listings++;
        s->listed = 1;
    }
    s->info = q->u.heartbeat.info;   /* already cleaned and bounded by the decoder */
    s->heartbeat_ms = n->now;
    memset(&ack, 0, sizeof ack);
    ack.type = MPLS_MSG_HEARTBEAT_ACK;
    ack.u.heartbeat_ack.interval_ms = n->lim.heartbeat_interval_ms;
    ack.u.heartbeat_ack.expiry_ms = n->lim.listing_expiry_ms;
    session_send_msg(n, s, &ack);
}

/* A game's responder session: a browser asking this host for its status. */
static void host_status(mpls_node *n, session *s, const mpls_msg *q)
{
    mpls_msg r;
    if (!n->hosting) {
        send_error(n, s, MPLS_ERR_NOT_HOSTING, MPLS_MSG_GETSTATUS);
        return;
    }
    memset(&r, 0, sizeof r);
    r.type = MPLS_MSG_STATUS;
    r.u.status.request_id = q->u.getstatus.request_id;
    r.u.status.info = n->host_info;
    r.u.status.player_count = (uint8_t)n->host_player_count;
    memcpy(r.u.status.player, n->host_players, sizeof r.u.status.player);
    session_send_msg(n, s, &r);
}

/* ------------------------------------------------------------------------------------------------------------------
 * the game client: its session to the list server, hosting, browsing, punching, relaying
 * ---------------------------------------------------------------------------------------------------------------- */
static void browser_changed(mpls_node *n, browser_row *r)
{
    n->browser_gen++;
    r->e.generation = n->browser_gen;
    if (n->cfg.callbacks.on_browser_entry)
        n->cfg.callbacks.on_browser_entry(n->cfg.callbacks.user, &r->e);
}

static void browser_finish(mpls_node *n, int state, int error)
{
    n->browser_state = state;
    n->browser_error = error;
    n->browser_gen++;
}

static void row_failed(mpls_node *n, int row)
{
    browser_row *r = &n->rows[row];
    r->state = ROW_FAILED;
    r->session = -1;
}

static void client_server_failed(mpls_node *n, int error)
{
    n->server_error = error;
    n->server_retry_ms = n->now + n->server_backoff_ms;
    n->server_backoff_ms = n->server_backoff_ms * 2 > RECONNECT_MAX_MS ? RECONNECT_MAX_MS : n->server_backoff_ms * 2;
    if (n->browser_state == MPLS_BROWSER_LISTING)
        browser_finish(n, MPLS_BROWSER_FAILED, error);
}

static int client_needs_server(const mpls_node *n)
{
    int i;
    if (n->hosting && n->host_listed)
        return 1;
    if (n->browser_state == MPLS_BROWSER_LISTING)
        return 1;
    for (i = 0; i < PENDING_SLOTS; i++)
        if (n->pend[i].used || n->crelay[i].channel)
            return 1;
    return 0;
}

static session *server_session(mpls_node *n)
{
    session *s = session_at(n, n->server_session);
    return s && s->state == S_OPEN ? s : NULL;
}

static void send_heartbeat(mpls_node *n, session *s)
{
    mpls_msg m;
    memset(&m, 0, sizeof m);
    m.type = MPLS_MSG_HEARTBEAT;
    m.u.heartbeat.info = n->host_info;
    session_send_msg(n, s, &m);
    n->hb_wait = 1;
    n->hb_next_ms = n->now + REQUEST_RETRY_MS * 2;
}

static void send_getservers(mpls_node *n, session *s)
{
    mpls_msg m;
    memset(&m, 0, sizeof m);
    m.type = MPLS_MSG_GETSERVERS;
    m.u.getservers.request_id = n->browse_req;
    m.u.getservers.game = n->browse_game;
    m.u.getservers.protocol = n->browse_protocol;
    m.u.getservers.filter = n->browse_filter;
    m.u.getservers.has_cursor = n->browse_has_cursor;
    memcpy(m.u.getservers.cursor, n->browse_cursor, 32);
    session_send_msg(n, s, &m);
    n->browse_next_ms = n->now + REQUEST_RETRY_MS;
}

static void client_on_open(mpls_node *n, int slot)
{
    session *s = &n->s[slot];
    if (s->purpose == P_SERVER) {
        n->server_backoff_ms = RECONNECT_MIN_MS;
        n->server_error = 0;
        n->hb_next_ms = n->now;   /* everything due goes out on the next update */
        n->hb_wait = 0;
        n->hb_tries = 0;
        n->browse_next_ms = n->now;
        n->browse_tries = 0;
    } else if (s->purpose == P_STATUS && s->row >= 0) {
        browser_row *r = &n->rows[s->row];
        if (s->rtt_ms >= 0 && (r->e.ping_ms < 0 || s->rtt_ms < r->e.ping_ms))
            r->e.ping_ms = s->rtt_ms;
    }
}

/* Rows: keyed by address. From a list: per-IP cap, and global-only when the server is on the internet. */
static int row_upsert(mpls_node *n, const mpls_addr *addr, const uint8_t *pk, const mpls_server_info *info,
                      int from_list)
{
    int i, free_row = -1, same_ip = 0;
    browser_row *r;
    if (pk && n->nbans && ban_find(n, pk, NULL))
        return -1;   /* a host on this player's block list is never shown or asked */
    for (i = 0; i < n->nrows; i++) {
        browser_row *e = &n->rows[i];
        if (e->state == ROW_FREE) {
            if (free_row < 0)
                free_row = i;
            continue;
        }
        if (mpls_addr_equal(&e->e.addr, addr)) {
            if (pk && sodium_memcmp(e->e.host_pk, pk, 32)) {
                memcpy(e->e.host_pk, pk, 32);   /* a new key at that address: ask it again */
                e->e.has_status = 0;
            }
            if (info && !e->e.has_status)
                e->e.info = *info;
            e->e.seen_ms = n->now;
            e->stale = 0;
            if (from_list)
                e->from_list = 1;
            if (e->state == ROW_DONE || e->state == ROW_FAILED) {
                e->state = ROW_NEW;
                e->tries = 0;
                e->asked_punch = 0;
            }
            browser_changed(n, e);
            return i;
        }
        if (from_list && e->e.addr.family == addr->family &&
            !memcmp(e->e.addr.ip, addr->ip, addr->family == 4 ? 4 : 16))
            same_ip++;
    }
    if (free_row < 0 && n->nrows < MPLS_MAX_BROWSER)
        free_row = n->nrows;
    if (free_row < 0)
        return -1;   /* MPLS_MAX_BROWSER rows: the rest are refused, never grown into */
    if (from_list && (same_ip >= ROWS_PER_IP_FROM_LIST || (n->server_is_global && !addr_is_global(addr))))
        return -1;
    r = &n->rows[free_row];
    memset(r, 0, sizeof *r);
    r->state = ROW_NEW;
    r->from_list = (uint8_t)from_list;
    r->session = -1;
    r->e.addr = *addr;
    mpls_addr_format(addr, r->e.addr_text, sizeof r->e.addr_text);
    if (pk)
        memcpy(r->e.host_pk, pk, 32);
    r->e.game = n->browse_game ? n->browse_game : n->cfg.game;
    if (info)
        r->e.info = *info;
    r->e.ping_ms = -1;
    r->e.seen_ms = n->now;
    if (n->nrows < free_row + 1)
        n->nrows = free_row + 1;
    browser_changed(n, r);
    return free_row;
}

static void request_punch(mpls_node *n, const uint8_t pk[32], uint8_t type)
{
    int i, free_slot = -1;
    for (i = 0; i < PENDING_SLOTS; i++) {
        if (n->pend[i].used && n->pend[i].type == type && !sodium_memcmp(n->pend[i].pk, pk, 32))
            return;
        if (!n->pend[i].used && free_slot < 0)
            free_slot = i;
    }
    if (free_slot < 0)
        return;
    n->pend[free_slot].used = 1;
    n->pend[free_slot].type = type;
    memcpy(n->pend[free_slot].pk, pk, 32);
    n->pend[free_slot].tries = 0;
    n->pend[free_slot].next_try_ms = n->now;
}

static void pend_done(mpls_node *n, uint8_t type, const uint8_t pk[32])
{
    int i;
    for (i = 0; i < PENDING_SLOTS; i++)
        if (n->pend[i].used && n->pend[i].type == type && (!pk || !sodium_memcmp(n->pend[i].pk, pk, 32)))
            n->pend[i].used = 0;
}

static void client_handle(mpls_node *n, int slot, const mpls_msg *m)
{
    session *s = &n->s[slot];
    int i;

    if (s->purpose == P_STATUS) {
        browser_row *r = s->row >= 0 ? &n->rows[s->row] : NULL;
        if (m->type == MPLS_MSG_STATUS && r && m->u.status.request_id == s->request_id) {
            r->e.info = m->u.status.info;
            r->e.player_count = m->u.status.player_count;
            memcpy(r->e.players, m->u.status.player, sizeof r->e.players);
            r->e.has_status = 1;
            r->e.seen_ms = n->now;
            r->state = ROW_DONE;
            r->session = -1;
            browser_changed(n, r);
        } else if (m->type == MPLS_MSG_ERROR && r) {
            row_failed(n, s->row);
        } else {
            return;   /* a host sends nothing else; keep waiting */
        }
        {   /* done with this host */
            mpls_msg bye;
            memset(&bye, 0, sizeof bye);
            bye.type = MPLS_MSG_BYE;
            session_send_msg(n, s, &bye);
            session_free(n, slot);
        }
        return;
    }
    if (s->purpose != P_SERVER)
        return;
    switch (m->type) {
    case MPLS_MSG_HEARTBEAT_ACK: {
        uint32_t iv = m->u.heartbeat_ack.interval_ms;
        iv = iv < 5000 ? 5000 : iv > 300000 ? 300000 : iv;   /* the server can't make us spin or vanish */
        n->hb_interval_ms = iv;
        n->hb_wait = 0;
        n->hb_tries = 0;
        n->hb_next_ms = n->now + iv;
        break;
    }
    case MPLS_MSG_SERVERS:
        if (n->browser_state != MPLS_BROWSER_LISTING || m->u.servers.request_id != n->browse_req)
            break;
        for (i = 0; i < m->u.servers.count; i++)
            row_upsert(n, &m->u.servers.item[i].addr, m->u.servers.item[i].pk, &m->u.servers.item[i].info, 1);
        if (m->u.servers.more && m->u.servers.count > 0) {
            memcpy(n->browse_cursor, m->u.servers.cursor, 32);
            n->browse_has_cursor = 1;
            n->browse_tries = 0;
            n->browse_req++;
            n->browse_next_ms = n->now + PAGE_GAP_MS;   /* paced under the server's limit, by time */
        } else {
            for (i = 0; i < n->nrows; i++)   /* rows of the last list that this one no longer has */
                if (n->rows[i].stale && n->rows[i].state != ROW_QUERYING) {
                    n->rows[i].state = ROW_FREE;
                    n->rows[i].stale = 0;
                }
            n->browser_state = MPLS_BROWSER_PINGING;
            n->browser_gen++;
        }
        break;
    case MPLS_MSG_INTRODUCE: {
        expected_punch *p = NULL;
        pend_done(n, 0, m->u.introduce.pk);
        for (i = 0; i < PENDING_SLOTS; i++)
            if (!n->punch[i].used || n->now > n->punch[i].until_ms) {
                p = &n->punch[i];
                break;
            }
        if (!p)
            break;
        memset(p, 0, sizeof *p);
        p->used = 1;
        p->peer = m->u.introduce.peer;
        memcpy(p->pk, m->u.introduce.pk, 32);
        memcpy(p->token, m->u.introduce.token, MPLS_TOKEN_BYTES);
        p->next_send_ms = n->now;
        p->until_ms = n->now + PUNCH_WAIT_MS;
        break;
    }
    case MPLS_MSG_RELAY_OPENED: {
        client_relay *c = NULL;
        pend_done(n, 1, m->u.relay_opened.pk);
        for (i = 0; i < PENDING_SLOTS; i++)
            if (n->crelay[i].channel == m->u.relay_opened.channel)
                return;   /* already have it (a repeat) */
        for (i = 0; i < PENDING_SLOTS; i++)
            if (!n->crelay[i].channel) {
                c = &n->crelay[i];
                break;
            }
        if (!c)
            break;
        c->channel = m->u.relay_opened.channel;
        memcpy(c->pk, m->u.relay_opened.pk, 32);
        if (n->cfg.callbacks.on_relay_open)
            n->cfg.callbacks.on_relay_open(n->cfg.callbacks.user, c->channel, c->pk);
        break;
    }
    case MPLS_MSG_RELAY_DATA:
        for (i = 0; i < PENDING_SLOTS; i++)
            if (n->crelay[i].channel && n->crelay[i].channel == m->u.relay_data.channel) {
                if (n->cfg.callbacks.on_relay_data)
                    n->cfg.callbacks.on_relay_data(n->cfg.callbacks.user, m->u.relay_data.channel,
                                                   m->u.relay_data.data, m->u.relay_data.size);
                break;
            }
        break;
    case MPLS_MSG_RELAY_CLOSE:
        for (i = 0; i < PENDING_SLOTS; i++)
            if (n->crelay[i].channel && n->crelay[i].channel == m->u.relay_close.channel) {
                n->crelay[i].channel = 0;
                if (n->cfg.callbacks.on_relay_closed)
                    n->cfg.callbacks.on_relay_closed(n->cfg.callbacks.user, m->u.relay_close.channel);
            }
        break;
    case MPLS_MSG_ERROR:
        switch (m->u.error.about) {
        case MPLS_MSG_GETSERVERS:
            if (n->browser_state == MPLS_BROWSER_LISTING && m->u.error.code == MPLS_ERR_RATE)
                n->browse_next_ms = n->now + REQUEST_RETRY_MS;   /* slow down; the tries still run out */
            else if (n->browser_state == MPLS_BROWSER_LISTING)
                browser_finish(n, MPLS_BROWSER_FAILED, MPLS_EINVAL);
            break;
        case MPLS_MSG_HEARTBEAT:
            n->hb_wait = 0;
            n->hb_next_ms = n->now + (m->u.error.code == MPLS_ERR_TOO_SOON ? 5000 : 60000);
            break;
        case MPLS_MSG_PUNCH_REQUEST:
            /* can't be introduced: the pending request ends; the join falls back to the relay */
            for (i = 0; i < PENDING_SLOTS; i++)
                if (n->pend[i].used && n->pend[i].type == 0 && n->pend[i].tries > 0)
                    n->pend[i].used = 0;
            break;
        case MPLS_MSG_RELAY_OPEN:
            for (i = 0; i < PENDING_SLOTS; i++)
                if (n->pend[i].used && n->pend[i].type == 1 && n->pend[i].tries > 0)
                    n->pend[i].used = 0;
            break;
        }
        break;
    default:
        break;
    }
}

static void on_punch(mpls_node *n, const mpls_addr *from, const uint8_t *d, size_t len)
{
    int i;
    if (len != PUNCH_BYTES || !(n->cfg.roles & MPLS_ROLE_CLIENT)) {
        n->stats.dropped_malformed++;
        return;
    }
    for (i = 0; i < PENDING_SLOTS; i++) {
        expected_punch *p = &n->punch[i];
        if (p->used && !p->done && n->now <= p->until_ms && !sodium_memcmp(p->token, d + 8, MPLS_TOKEN_BYTES)) {
            p->done = 1;   /* once: a repeated punch tells nothing new */
            if (n->cfg.callbacks.on_punched)
                n->cfg.callbacks.on_punched(n->cfg.callbacks.user, from, p->pk);
            return;
        }
    }
    n->stats.dropped_auth++;
}

static void on_version(mpls_node *n, const mpls_addr *from, const uint8_t *d, size_t len)
{
    session *s = session_at(n, n->server_session);
    (void)d;
    if (len != VERSION_BYTES || !s || s->state != S_HELLO || !mpls_addr_equal(&s->peer, from))
        return;
    session_free(n, n->server_session);
    client_server_failed(n, MPLS_EVERSION);
}

/* ------------------------------------------------------------------------------------------------------------------
 * dispatch of an authenticated inner message
 * ---------------------------------------------------------------------------------------------------------------- */
static void dispatch(mpls_node *n, int slot, const mpls_header *h, const uint8_t *inner, size_t len)
{
    mpls_msg m;   /* about 7 KB on the stack (a SERVERS page) */
    session *s = &n->s[slot];
    (void)h;

    if (!mpls_msg_decode(inner, len, &m)) {
        n->stats.dropped_malformed++;
        return;
    }
    if (m.type == MPLS_MSG_BYE) {
        session_free(n, slot);
        return;
    }
    if (m.type == MPLS_MSG_KEEPALIVE) {
        /* the server answers a client's keep-alive (same size, inside the session), so a client can tell a server
         * that went away from one that had nothing to say; INIT's own keep-alive is already answered by ACCEPT */
        if (!s->initiator && (n->cfg.roles & (MPLS_ROLE_MASTER | MPLS_ROLE_RELAY)) && n->now != s->created_ms)
            session_send_msg(n, s, &m);
        return;
    }
    if (s->initiator) {
        client_handle(n, slot, &m);
        return;
    }
    /* responder: what this node's roles allow */
    if (n->cfg.roles & (MPLS_ROLE_MASTER | MPLS_ROLE_RELAY)) {
        switch (m.type) {
        case MPLS_MSG_HEARTBEAT:
            if (n->cfg.roles & MPLS_ROLE_MASTER)
                master_heartbeat(n, s, &m);
            return;
        case MPLS_MSG_UNLIST:
            unlist(n, s);
            return;
        case MPLS_MSG_GETSERVERS:
            if (!rate_allow(n, &s->peer, 2)) {   /* a page costs the server more than a packet */
                send_error(n, s, MPLS_ERR_RATE, MPLS_MSG_GETSERVERS);
                return;
            }
            if (n->cfg.roles & MPLS_ROLE_MASTER)
                master_getservers(n, s, &m);
            return;
        case MPLS_MSG_PUNCH_REQUEST:
            if (rate_allow(n, &s->peer, 2))
                master_introduce(n, slot, &m);
            return;
        case MPLS_MSG_RELAY_OPEN:
            relay_open(n, slot, &m);
            return;
        case MPLS_MSG_RELAY_DATA:
            relay_data(n, slot, &m);
            return;
        case MPLS_MSG_RELAY_CLOSE: {
            relay_channel *c = relay_find(n, m.u.relay_close.channel);
            if (c && ((c->a == slot && c->a_index == s->local_index) || (c->b == slot && c->b_index == s->local_index)))
                relay_close_channel(n, c, slot);
            return;
        }
        default:
            n->stats.dropped_malformed++;
            return;
        }
    }
    if (m.type == MPLS_MSG_GETSTATUS)
        host_status(n, s, &m);
    else
        n->stats.dropped_malformed++;
}

/* ------------------------------------------------------------------------------------------------------------------
 * the public calls
 * ---------------------------------------------------------------------------------------------------------------- */
mpls_node *mpls_node_create(const mpls_node_config *cfg, uint64_t now_ms)
{
    mpls_node *n;
    uint32_t ipcap = 64;
    if (!cfg || !cfg->callbacks.send || !cfg->roles || cfg->limits.max_sessions <= 0 ||
        cfg->limits.max_sessions > 0xFFFFF || cfg->limits.packets_per_second == 0 ||
        cfg->limits.handshakes_per_second == 0 || cfg->limits.max_relay_channels < 0 ||
        cfg->limits.max_relay_channels > 1000000 || cfg->limits.max_bans < 0 || cfg->limits.max_bans > (1 << 22) ||
        cfg->limits.max_listings_per_key < 0)
        return NULL;
    if ((cfg->roles & MPLS_ROLE_CLIENT) && (cfg->roles & (MPLS_ROLE_MASTER | MPLS_ROLE_RELAY)))
        return NULL;   /* a server is a server; a game is a client */
    if (sodium_init() < 0)
        return NULL;
    n = (mpls_node *)calloc(1, sizeof *n);
    if (!n)
        return NULL;
    n->cfg = *cfg;
    n->lim = cfg->limits;
    n->now = now_ms;
    n->ns = n->lim.max_sessions;
    n->server_session = -1;
    n->server_backoff_ms = RECONNECT_MIN_MS;
    n->hb_interval_ms = 15000;
    n->s = (session *)calloc((size_t)n->ns, sizeof *n->s);
    while (ipcap < (uint32_t)n->ns * 2u)
        ipcap <<= 1;
    n->ip = (ip_entry *)calloc(ipcap, sizeof *n->ip);
    n->ip_mask = ipcap - 1;
    n->nrelay = (cfg->roles & MPLS_ROLE_RELAY) ? n->lim.max_relay_channels : 0;
    n->relay = n->nrelay ? (relay_channel *)calloc((size_t)n->nrelay, sizeof *n->relay) : NULL;
    n->bans = n->lim.max_bans ? (uint8_t(*)[32])calloc((size_t)n->lim.max_bans, 32) : NULL;
    if (cfg->roles & MPLS_ROLE_CLIENT)   /* browser rows (about 4 MB) are made on the first browse, not here */
        n->server_is_global = cfg->server.family ? (uint8_t)addr_is_global(&cfg->server) : 1;
    if (!n->s || !n->ip || (n->nrelay && !n->relay) || (n->lim.max_bans && !n->bans) ||
        !map_init(&n->by_ephemeral, n->ns) || !map_init(&n->by_key, n->ns)) {
        mpls_node_destroy(n);
        return NULL;
    }
    randombytes_buf(n->hash_key, sizeof n->hash_key);
    randombytes_buf(n->cookie_secret, sizeof n->cookie_secret);
    n->cookie_epoch = now_ms / COOKIE_EPOCH_MS;
    n->hs_window_ms = now_ms;
    return n;
}

void mpls_node_destroy(mpls_node *n)
{
    if (!n)
        return;
    if (n->s)
        sodium_memzero(n->s, (size_t)n->ns * sizeof *n->s);
    free(n->s);
    free(n->ip);
    free(n->relay);
    free(n->bans);
    free(n->rows);
    free(n->by_ephemeral.slot);
    free(n->by_key.slot);
    sodium_memzero(n, sizeof *n);
    free(n);
}

void mpls_node_input(mpls_node *n, const mpls_addr *from, const uint8_t *data, size_t size, uint64_t now_ms)
{
    mpls_header h;
    if (!n || !from || !data)
        return;
    if (now_ms > n->now)
        n->now = now_ms;   /* never backwards */
    n->stats.rx_packets++;
    n->stats.rx_bytes += size;
    if (size > MPLS_MAX_DATAGRAM || !mpls_header_decode(data, size, &h) || (from->family != 4 && from->family != 6)) {
        n->stats.dropped_malformed++;
        return;
    }
    if (!rate_allow(n, from, 1)) {
        n->stats.dropped_rate++;
        return;
    }
    if (h.version != MPLS_VERSION && h.type != MPLS_PKT_HELLO) {
        n->stats.dropped_version++;
        if (h.type == MPLS_PKT_VERSION && h.version == MPLS_VERSION)
            on_version(n, from, data, size);
        return;
    }
    switch (h.type) {
    case MPLS_PKT_HELLO:
        on_hello(n, from, &h, data, size);
        break;
    case MPLS_PKT_CHALLENGE:
        on_challenge(n, from, data, size);
        break;
    case MPLS_PKT_INIT:
        on_init(n, from, &h, data, size);
        break;
    case MPLS_PKT_ACCEPT:
        on_accept(n, from, data, size);
        break;
    case MPLS_PKT_PUNCH:
        on_punch(n, from, data, size);
        break;
    case MPLS_PKT_VERSION:
        on_version(n, from, data, size);
        break;
    case MPLS_PKT_SEALED:
        on_sealed(n, from, &h, data, size);
        break;
    default:
        n->stats.dropped_malformed++;
        break;
    }
}

static void client_update(mpls_node *n)
{
    session *srv = server_session(n);
    int i, in_flight = 0;

    /* the session to the list server: made when something needs it, kept alive while it does */
    if (client_needs_server(n)) {
        if (n->server_session < 0 && n->cfg.server.family && n->now >= n->server_retry_ms) {
            uint8_t ka[1] = {MPLS_MSG_KEEPALIVE};
            n->server_session = initiator_start(n, P_SERVER, &n->cfg.server,
                                                n->cfg.server_pk_known ? n->cfg.server_pk : NULL, ka, 1);
            if (n->server_session < 0)
                client_server_failed(n, MPLS_EFULL);
        } else if (n->server_session < 0 && !n->cfg.server.family &&
                   n->browser_state == MPLS_BROWSER_LISTING) {
            browser_finish(n, MPLS_BROWSER_FAILED, MPLS_ENOTCONN);
        }
        if (srv && n->now - srv->last_rx_ms > SERVER_SILENT_MS) {   /* it went away (or restarted): start over */
            session_free(n, n->server_session);
            srv = NULL;
            client_server_failed(n, MPLS_ETIMEDOUT);
            n->server_retry_ms = n->now;
        }
    } else if (srv && n->now - srv->last_tx_ms > KEEPALIVE_MS * 2) {
        mpls_msg bye;
        memset(&bye, 0, sizeof bye);
        bye.type = MPLS_MSG_BYE;
        session_send_msg(n, srv, &bye);
        session_free(n, n->server_session);
        srv = NULL;
    }
    if (srv) {
        if (n->hosting && n->host_listed && n->now >= n->hb_next_ms) {
            if (n->hb_wait && ++n->hb_tries > REQUEST_TRIES) {
                session_free(n, n->server_session);
                client_server_failed(n, MPLS_ETIMEDOUT);
                n->server_retry_ms = n->now;
                return;
            }
            send_heartbeat(n, srv);
        }
        if (n->browser_state == MPLS_BROWSER_LISTING && n->now >= n->browse_next_ms) {
            if (++n->browse_tries > REQUEST_TRIES)
                browser_finish(n, MPLS_BROWSER_FAILED, MPLS_ETIMEDOUT);
            else
                send_getservers(n, srv);
        }
        for (i = 0; i < PENDING_SLOTS; i++) {
            pending_req *p = &n->pend[i];
            mpls_msg m;
            if (!p->used || n->now < p->next_try_ms)
                continue;
            if (++p->tries > REQUEST_TRIES) {
                p->used = 0;
                continue;
            }
            memset(&m, 0, sizeof m);
            m.type = p->type ? MPLS_MSG_RELAY_OPEN : MPLS_MSG_PUNCH_REQUEST;
            memcpy(p->type ? m.u.relay_open.pk : m.u.punch_request.pk, p->pk, 32);
            session_send_msg(n, srv, &m);
            p->next_try_ms = n->now + REQUEST_RETRY_MS;
        }
        if (client_needs_server(n) && n->now - srv->last_tx_ms >= KEEPALIVE_MS) {
            /* keeps the NAT's mapping to the server open while something needs it; an idle session is closed
             * after 2 x KEEPALIVE_MS (above) and made again on the next refresh */
            mpls_msg ka;
            memset(&ka, 0, sizeof ka);
            ka.type = MPLS_MSG_KEEPALIVE;
            session_send_msg(n, srv, &ka);
        }
    }

    /* punches: each side sends a few, a quarter second apart */
    for (i = 0; i < PENDING_SLOTS; i++) {
        expected_punch *p = &n->punch[i];
        if (!p->used)
            continue;
        if (n->now > p->until_ms) {
            p->used = 0;
            continue;
        }
        if (p->sent < PUNCH_SENDS && n->now >= p->next_send_ms) {
            uint8_t pkt[PUNCH_BYTES];
            memset(pkt, 0, sizeof pkt);
            header_into(n, MPLS_PKT_PUNCH, pkt);
            memcpy(pkt + 8, p->token, MPLS_TOKEN_BYTES);
            send_raw(n, &p->peer, pkt, sizeof pkt);
            p->sent++;
            p->next_send_ms = n->now + PUNCH_GAP_MS;
        }
    }

    /* status queries: a few at a time, each with its own retries */
    if (n->rows && n->browser_state != MPLS_BROWSER_FAILED) {
        int busy = 0;
        for (i = 0; i < n->nrows; i++)
            if (n->rows[i].state == ROW_QUERYING)
                in_flight++;
        for (i = 0; i < n->nrows; i++) {
            browser_row *r = &n->rows[i];
            if (r->state == ROW_NEW && in_flight < STATUS_IN_FLIGHT) {
                uint8_t q[8];
                mpls_msg gs;
                size_t ql;
                memset(&gs, 0, sizeof gs);
                gs.type = MPLS_MSG_GETSTATUS;
                randombytes_buf(&r->request_id, sizeof r->request_id);
                gs.u.getstatus.request_id = r->request_id;
                ql = mpls_msg_encode(&gs, q, sizeof q);
                static const uint8_t zero_pk[32] = {0};
                r->session = initiator_start(n, P_STATUS, &r->e.addr,
                                             sodium_memcmp(r->e.host_pk, zero_pk, 32) ? r->e.host_pk : NULL, q, ql);
                if (r->session < 0)
                    continue;   /* no free session yet: next update */
                n->s[r->session].row = i;
                n->s[r->session].request_id = r->request_id;
                r->state = ROW_QUERYING;
                in_flight++;
            }
            if (r->state == ROW_NEW || r->state == ROW_QUERYING)
                busy = 1;
        }
        if (!busy && n->browser_state == MPLS_BROWSER_PINGING)
            browser_finish(n, MPLS_BROWSER_DONE, MPLS_OK);
    }

    /* retries of handshakes this side started */
    for (i = 0; i < n->ns; i++) {
        session *s = &n->s[i];
        if (s->state == S_FREE || !s->initiator || (s->state != S_HELLO && s->state != S_INIT) ||
            n->now < s->next_try_ms)
            continue;
        if (++s->tries > (s->purpose == P_STATUS ? STATUS_TRIES : HANDSHAKE_TRIES)) {
            int purpose = s->purpose, row = s->row;
            session_free(n, i);
            if (purpose == P_SERVER)
                client_server_failed(n, MPLS_ETIMEDOUT);
            else if (row >= 0)
                row_failed(n, row);
            continue;
        }
        if (s->purpose == P_STATUS && s->row >= 0 && s->tries == 2 && !n->rows[s->row].asked_punch &&
            n->rows[s->row].from_list) {
            /* no answer yet: maybe its NAT drops strangers. Ask the server to introduce us (it punches back). */
            n->rows[s->row].asked_punch = 1;
            request_punch(n, n->rows[s->row].e.host_pk, 0);
        }
        if (s->state == S_HELLO)
            initiator_send_hello(n, s);
        else if (s->tries > 3) {   /* the cookie may have aged out: start again from HELLO */
            s->state = S_HELLO;
            initiator_send_hello(n, s);
        } else {
            send_raw(n, &s->peer, s->init_pkt, s->init_len);
        }
        s->next_try_ms = n->now + (s->purpose == P_STATUS ? STATUS_RETRY_MS : HELLO_RETRY_MS * (uint64_t)s->tries);
    }
}

void mpls_node_update(mpls_node *n, uint64_t now_ms)
{
    int i;
    if (!n)
        return;
    if (now_ms > n->now)
        n->now = now_ms;
    cookie_rotate(n);

    /* expiry of responder sessions and listings */
    for (i = 0; i < n->ns; i++) {
        session *s = &n->s[i];
        if (s->state == S_FREE || s->initiator)
            continue;
        if (s->listed && n->now - s->heartbeat_ms > n->lim.listing_expiry_ms)
            unlist(n, s);
        if (n->now - s->last_rx_ms > n->lim.session_idle_ms)
            session_free(n, i);
    }
    for (i = 0; i < n->nrelay; i++)
        if (n->relay[i].id && n->now - n->relay[i].last_ms > n->lim.relay_idle_ms)
            relay_close_channel(n, &n->relay[i], -1);
    /* open status sessions this side started that never got their answer */
    for (i = 0; i < n->ns; i++) {
        session *s = &n->s[i];
        if (s->state == S_OPEN && s->initiator && s->purpose == P_STATUS &&
            n->now - s->last_rx_ms > STATUS_RETRY_MS * STATUS_TRIES) {
            int row = s->row;
            session_free(n, i);
            if (row >= 0)
                row_failed(n, row);
        }
    }
    if (n->cfg.roles & MPLS_ROLE_CLIENT)
        client_update(n);
}

int mpls_node_set_server(mpls_node *n, const mpls_addr *server, const uint8_t *pk)
{
    int i;
    if (!n || !(n->cfg.roles & MPLS_ROLE_CLIENT) || !server || (server->family != 4 && server->family != 6))
        return MPLS_EINVAL;
    if (n->server_session >= 0)
        session_free(n, n->server_session);
    n->cfg.server = *server;
    n->cfg.server_pk_known = pk != NULL;
    if (pk)
        memcpy(n->cfg.server_pk, pk, 32);
    n->server_is_global = (uint8_t)addr_is_global(server);
    n->server_retry_ms = n->now;
    n->server_backoff_ms = RECONNECT_MIN_MS;
    for (i = 0; n->rows && i < n->nrows; i++)
        if (n->rows[i].from_list && n->rows[i].state != ROW_QUERYING)
            n->rows[i].state = ROW_FREE;
    n->browser_gen++;
    return MPLS_OK;
}

int mpls_node_host(mpls_node *n, const mpls_server_info *info, const mpls_player *players, int count, int listed)
{
    char clean[MPLS_MAX_TEXT + 1];
    int i;
    if (!n || !(n->cfg.roles & MPLS_ROLE_CLIENT) || count < 0)
        return MPLS_EINVAL;
    if (!info) {
        session *srv = server_session(n);
        if (srv && n->host_listed) {
            mpls_msg m;
            memset(&m, 0, sizeof m);
            m.type = MPLS_MSG_UNLIST;
            session_send_msg(n, srv, &m);
        }
        n->hosting = n->host_listed = 0;
        return MPLS_OK;
    }
    if (!info->game_port || info->players > info->max_players)
        return MPLS_EINVAL;
    if (count > (int)MPLS_MAX_PLAYERS)
        count = (int)MPLS_MAX_PLAYERS;
    n->host_info = *info;
    /* our own text goes out cleaned, as anyone else's is checked */
    mpls_clean_text(info->name, strnlen(info->name, sizeof info->name), clean, sizeof clean, MPLS_MAX_TEXT);
    memcpy(n->host_info.name, clean, sizeof clean);
    mpls_clean_text(info->map, strnlen(info->map, sizeof info->map), clean, sizeof clean, MPLS_MAX_TEXT);
    memcpy(n->host_info.map, clean, sizeof clean);
    mpls_clean_text(info->mode, strnlen(info->mode, sizeof info->mode), clean, sizeof clean, MPLS_MAX_TEXT);
    memcpy(n->host_info.mode, clean, sizeof clean);
    mpls_clean_text(info->build, strnlen(info->build, sizeof info->build), clean, sizeof clean, MPLS_MAX_BUILD);
    memcpy(n->host_info.build, clean, MPLS_MAX_BUILD + 1);
    memset(n->host_players, 0, sizeof n->host_players);
    for (i = 0; i < count && players; i++)
        n->host_players[i] = players[i];
    n->host_player_count = players ? count : 0;
    if (listed && !n->host_listed)
        n->hb_next_ms = n->now;
    else if (listed && !n->hb_wait && n->hb_next_ms > n->now + n->lim.heartbeat_min_interval_ms)
        n->hb_next_ms = n->now + n->lim.heartbeat_min_interval_ms;   /* a change goes out soon, not at once */
    if (!listed && n->host_listed) {
        session *srv = server_session(n);
        if (srv) {
            mpls_msg m;
            memset(&m, 0, sizeof m);
            m.type = MPLS_MSG_UNLIST;
            session_send_msg(n, srv, &m);
        }
    }
    n->hosting = 1;
    n->host_listed = listed ? 1 : 0;
    return MPLS_OK;
}

static int rows_ready(mpls_node *n)
{
    if (!n->rows)
        n->rows = (browser_row *)calloc(MPLS_MAX_BROWSER, sizeof *n->rows);
    return n->rows != NULL;
}

int mpls_node_browser_refresh(mpls_node *n, uint8_t game, uint32_t protocol, uint8_t filter)
{
    int i;
    if (!n || !(n->cfg.roles & MPLS_ROLE_CLIENT) || game >= MPLS_GAME_COUNT)
        return MPLS_EINVAL;
    if (!n->cfg.server.family)
        return MPLS_ENOTCONN;
    if (!rows_ready(n))
        return MPLS_ENOMEM;
    /* old list rows that aren't in the new list go when it ends; old ones keep showing meanwhile */
    for (i = 0; i < n->nrows; i++)
        if (n->rows[i].from_list && n->rows[i].state != ROW_FREE)
            n->rows[i].stale = 1;
    n->browse_game = game ? game : n->cfg.game;
    n->browse_protocol = protocol;
    n->browse_filter = filter;
    n->browse_has_cursor = 0;
    randombytes_buf(&n->browse_req, sizeof n->browse_req);
    n->browse_tries = 0;
    n->browse_next_ms = n->now;
    n->browser_state = MPLS_BROWSER_LISTING;
    n->browser_error = 0;
    n->browser_gen++;
    if (n->server_session < 0)
        n->server_retry_ms = n->now;   /* a refresh asked by the player doesn't wait for a back-off */
    return MPLS_OK;
}

void mpls_node_browser_cancel(mpls_node *n)
{
    int i;
    if (!n || !n->rows)
        return;
    for (i = 0; i < n->ns; i++)
        if (n->s[i].state != S_FREE && n->s[i].initiator && n->s[i].purpose == P_STATUS)
            session_free(n, i);
    for (i = 0; i < n->nrows; i++)
        if (n->rows[i].state == ROW_QUERYING || n->rows[i].state == ROW_NEW)
            n->rows[i].state = ROW_FAILED;
    browser_finish(n, MPLS_BROWSER_FAILED, MPLS_ECANCELED);
}

int mpls_node_browser_state(const mpls_node *n, uint32_t *generation, const char **reason)
{
    if (!n)
        return MPLS_BROWSER_IDLE;
    if (generation)
        *generation = n->browser_gen;
    if (reason)
        *reason = n->browser_state == MPLS_BROWSER_FAILED ? mpls_strerror(n->browser_error) : "";
    return n->browser_state;
}

int mpls_node_browser_list(const mpls_node *n, mpls_browser_entry *out, int most)
{
    int i, k = 0;
    if (!n || !n->rows || !out)
        return 0;
    for (i = 0; i < n->nrows && k < most; i++)
        if (n->rows[i].state != ROW_FREE)
            out[k++] = n->rows[i].e;
    return k;
}

int mpls_node_browser_query(mpls_node *n, const mpls_addr *host, const uint8_t *host_pk)
{
    if (!n || !(n->cfg.roles & MPLS_ROLE_CLIENT) || !host || (host->family != 4 && host->family != 6) || !host->port)
        return MPLS_EINVAL;
    if (!rows_ready(n))
        return MPLS_ENOMEM;
    if (row_upsert(n, host, host_pk, NULL, 0) < 0)
        return MPLS_EFULL;
    if (n->browser_state != MPLS_BROWSER_LISTING) {   /* the row is asked now; DONE again when it has answered */
        n->browser_state = MPLS_BROWSER_PINGING;
        n->browser_error = 0;
    }
    return MPLS_OK;
}

int mpls_node_punch(mpls_node *n, const uint8_t pk[32])
{
    if (!n || !(n->cfg.roles & MPLS_ROLE_CLIENT) || !pk)
        return MPLS_EINVAL;
    request_punch(n, pk, 0);
    return MPLS_OK;
}

int mpls_node_relay_open(mpls_node *n, const uint8_t pk[32])
{
    if (!n || !(n->cfg.roles & MPLS_ROLE_CLIENT) || !pk)
        return MPLS_EINVAL;
    request_punch(n, pk, 1);
    return MPLS_OK;
}

int mpls_node_relay_send(mpls_node *n, uint32_t channel, const void *data, size_t size)
{
    session *srv;
    mpls_msg m;
    int i;
    if (!n || !data || !size)
        return MPLS_EINVAL;
    if (size > MPLS_RELAY_MAX_PAYLOAD)
        return MPLS_ESIZE;   /* refused whole: never split or cut */
    for (i = 0; i < PENDING_SLOTS; i++)
        if (n->crelay[i].channel == channel && channel)
            break;
    if (i == PENDING_SLOTS)
        return MPLS_ENOTFOUND;
    srv = server_session(n);
    if (!srv)
        return MPLS_ENOTCONN;
    memset(&m, 0, sizeof m);
    m.type = MPLS_MSG_RELAY_DATA;
    m.u.relay_data.channel = channel;
    m.u.relay_data.data = (const uint8_t *)data;
    m.u.relay_data.size = size;
    session_send_msg(n, srv, &m);
    return MPLS_OK;
}

void mpls_node_relay_close(mpls_node *n, uint32_t channel)
{
    session *srv;
    mpls_msg m;
    int i;
    if (!n)
        return;
    for (i = 0; i < PENDING_SLOTS; i++)
        if (n->crelay[i].channel == channel && channel)
            n->crelay[i].channel = 0;
    srv = server_session(n);
    if (!srv)
        return;
    memset(&m, 0, sizeof m);
    m.type = MPLS_MSG_RELAY_CLOSE;
    m.u.relay_close.channel = channel;
    session_send_msg(n, srv, &m);
}

int mpls_node_ban(mpls_node *n, const uint8_t pk[32])
{
    int at, i;
    if (!n || !pk)
        return MPLS_EINVAL;
    if (!ban_find(n, pk, &at)) {
        if (n->nbans >= n->lim.max_bans)
            return MPLS_EFULL;
        memmove(n->bans[at + 1], n->bans[at], (size_t)(n->nbans - at) * 32);
        memcpy(n->bans[at], pk, 32);
        n->nbans++;
    }
    /* it takes effect at once: that key's sessions (and with them its listings and relay channels) end */
    for (i = 0; i < n->ns; i++) {
        session *s = &n->s[i];
        if (s->state != S_FREE && s->peer_pk_known && !sodium_memcmp(s->peer_pk, pk, 32) &&
            !(s->initiator && s->purpose == P_SERVER))
            session_free(n, i);
    }
    for (i = 0; n->rows && i < n->nrows; i++)
        if (n->rows[i].state != ROW_FREE && !sodium_memcmp(n->rows[i].e.host_pk, pk, 32)) {
            session *t = session_at(n, n->rows[i].session);
            if (t && t->row == i)
                session_free(n, n->rows[i].session);
            n->rows[i].session = -1;
            n->rows[i].state = ROW_FREE;
            n->browser_gen++;
        }
    return MPLS_OK;
}

int mpls_node_unban(mpls_node *n, const uint8_t pk[32])
{
    int at;
    if (!n || !pk)
        return MPLS_EINVAL;
    if (!ban_find(n, pk, &at))
        return MPLS_ENOTFOUND;
    memmove(n->bans[at], n->bans[at + 1], (size_t)(n->nbans - at - 1) * 32);
    n->nbans--;
    return MPLS_OK;
}

int mpls_node_is_banned(const mpls_node *n, const uint8_t pk[32])
{
    return n && pk && n->nbans && ban_find(n, pk, NULL);
}

void mpls_node_ban_clear(mpls_node *n)
{
    if (n)
        n->nbans = 0;
}

int mpls_node_ban_count(const mpls_node *n)
{
    return n ? n->nbans : 0;
}

void mpls_node_stats(const mpls_node *n, mpls_stats *out)
{
    if (n && out)
        *out = n->stats;
}

#ifdef MPLS_FUZZING
/* Fuzzing only (never in a game or server build): hand `inner` to the dispatcher as if it had arrived sealed on an
 * open session, so the fuzzer reaches every handler behind the crypto. as_initiator picks the client's side (the
 * answers a server sends) or the responder's (what a client asks a server or host). */
void mpls_fuzz_dispatch(mpls_node *n, int as_initiator, int purpose, const uint8_t *inner, size_t len, uint64_t now)
{
    /* responders: purpose 0..3 picks one of four sessions; 0/1 share one key and 2/3 another, and odd ones list
     * another game, so the per-key and per-(key, game) listing rules and bans are reached too */
    mpls_addr peer = {4, {9, 9, 9, 9}, 9999};
    mpls_header h = {MPLS_VERSION, MPLS_PKT_SEALED, MPLS_GAME_COD3, 0};
    int slot = -1, i;
    if (!as_initiator)
        peer.port = (uint16_t)(9990 + (purpose & 3));
    if (now > n->now)
        n->now = now;
    for (i = 0; i < n->ns; i++)
        if (n->s[i].state == S_OPEN && n->s[i].initiator == (as_initiator ? 1 : 0) &&
            (as_initiator ? n->s[i].purpose == purpose : mpls_addr_equal(&n->s[i].peer, &peer))) {
            slot = i;
            break;
        }
    if (slot < 0) {
        slot = session_alloc(n, &peer);
        if (slot < 0)
            return;
        n->s[slot].state = S_OPEN;
        n->s[slot].initiator = (uint8_t)(as_initiator ? 1 : 0);
        n->s[slot].purpose = (uint8_t)(as_initiator ? purpose : P_RESPONDER);
        n->s[slot].game = (uint8_t)(!as_initiator && (purpose & 1) ? MPLS_GAME_BRO : MPLS_GAME_COD3);
        if (as_initiator)
            randombytes_buf(n->s[slot].peer_pk, 32);
        else
            memset(n->s[slot].peer_pk, 0xA0 + ((purpose >> 1) & 1), 32);
        n->s[slot].peer_pk_known = 1;
        n->s[slot].ip_slot = (int)(ip_get(n, &peer, 1) - n->ip);
        n->ip[n->s[slot].ip_slot].sessions++;
        if (n->cfg.roles & MPLS_ROLE_MASTER)
            map_put(&n->by_key, keyed_hash(n, n->s[slot].peer_pk, 32), slot);
        if (as_initiator && purpose == P_SERVER)
            n->server_session = slot;
        if (as_initiator && purpose == P_STATUS && n->rows) {
            n->rows[0].state = ROW_QUERYING;
            n->nrows = n->nrows ? n->nrows : 1;
            n->s[slot].row = 0;
        }
    }
    dispatch(n, slot, &h, inner, len);
}
#endif
