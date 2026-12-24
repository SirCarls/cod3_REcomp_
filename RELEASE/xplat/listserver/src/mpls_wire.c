/* mpls_wire.c: MPLS's byte codec (PROTOCOL.md section 4), addresses, key text, game ids and the text cleaner.
 * Pure C11: no sockets, no allocation, no libsodium. Every number on the wire is big-endian (network order), written
 * and read byte by byte: no struct is ever copied to or from the wire, so packing and the host's byte order don't
 * matter. [mp-listserver] 2026-12-14. Project code, MIT. */
#include "mpls/mpls.h"

#include <string.h>

static const uint8_t mpls_magic[4] = {'M', 'P', 'L', 'S'};

const char *mpls_strerror(int r)
{
    switch (r) {
    case MPLS_OK: return "";
    case MPLS_EINVAL: return "invalid request";
    case MPLS_ENOMEM: return "out of memory";
    case MPLS_EFULL: return "server full";
    case MPLS_ENOTCONN: return "not connected to the list server";
    case MPLS_ETIMEDOUT: return "list server not answering";
    case MPLS_EKEY: return "list server key changed";
    case MPLS_ERATE: return "too many requests";
    case MPLS_ENOTFOUND: return "not found";
    case MPLS_EVERSION: return "list server version mismatch";
    case MPLS_ESIZE: return "too big";
    case MPLS_ECRYPTO: return "encryption unavailable";
    case MPLS_EBUSY: return "busy";
    case MPLS_ECANCELED: return "canceled";
    default: return "error";
    }
}

static const char *const game_names[MPLS_GAME_COUNT] = {
    "", "cod3mp", "bro", "fh", "waw", "cod2", "cod4", "bo1", "uo", "codclassic"};

const char *mpls_game_name(uint8_t game)
{
    return game < MPLS_GAME_COUNT ? game_names[game] : "";
}

uint8_t mpls_game_from_name(const char *name)
{
    uint8_t g;
    if (!name)
        return MPLS_GAME_ANY;
    if (!strcmp(name, "cod3"))
        return MPLS_GAME_COD3;
    for (g = 1; g < MPLS_GAME_COUNT; g++)
        if (!strcmp(name, game_names[g]))
            return g;
    return MPLS_GAME_ANY;
}

/* ---- the text cleaner ---- */

/* One UTF-8 character: its length (1-4), or 0 for a bad, overlong, surrogate or cut sequence. */
static size_t utf8_char(const uint8_t *s, size_t size, size_t at, uint32_t *cp)
{
    size_t n, i;
    uint32_t v, least;
    uint8_t b0 = s[at];

    if (b0 < 0x80) {
        *cp = b0;
        return 1;
    }
    if ((b0 & 0xE0) == 0xC0)
        n = 2, v = b0 & 0x1Fu, least = 0x80;
    else if ((b0 & 0xF0) == 0xE0)
        n = 3, v = b0 & 0x0Fu, least = 0x800;
    else if ((b0 & 0xF8) == 0xF0)
        n = 4, v = b0 & 0x07u, least = 0x10000;
    else
        return 0;
    if (at + n > size)
        return 0;
    for (i = 1; i < n; i++) {
        if ((s[at + i] & 0xC0) != 0x80)
            return 0;
        v = (v << 6) | (s[at + i] & 0x3Fu);
    }
    if (v < least || v > 0x10FFFF || (v >= 0xD800 && v <= 0xDFFF))
        return 0;
    *cp = v;
    return n;
}

/* Control characters, and the invisible and direction marks that can disguise a name (zero-width, bidi
 * embeddings/overrides/isolates, word joiner, byte order mark). */
static int allowed_char(uint32_t c)
{
    if (c < 0x20 || c == 0x7F || (c >= 0x80 && c < 0xA0))
        return 0;
    if ((c >= 0x200B && c <= 0x200F) || (c >= 0x202A && c <= 0x202E) || (c >= 0x2060 && c <= 0x2069) ||
        c == 0xFEFF || c == 0x00AD)
        return 0;
    return 1;
}

size_t mpls_clean_text(const char *in, size_t in_size, char *out, size_t out_size, size_t max_bytes)
{
    const uint8_t *s = (const uint8_t *)in;
    size_t at = 0, n = 0;

    if (!out || !out_size)
        return 0;
    if (max_bytes > out_size - 1)
        max_bytes = out_size - 1;
    while (in && at < in_size && s[at]) {
        uint32_t cp;
        size_t len = utf8_char(s, in_size, at, &cp);
        if (!len) {   /* a bad byte is dropped, the rest is kept */
            at++;
            continue;
        }
        if (allowed_char(cp)) {
            if (n + len > max_bytes)
                break;
            memcpy(out + n, s + at, len);
            n += len;
        }
        at += len;
    }
    out[n] = 0;
    return n;
}

/* ---- writer and reader: every access checks its bounds; the first failure sticks ---- */
typedef struct wbuf {
    uint8_t *p;
    size_t cap, len;
    int bad;
} wbuf;
typedef struct rbuf {
    const uint8_t *p;
    size_t len, pos;
    int bad;
} rbuf;

static void w_bytes(wbuf *w, const void *d, size_t n)
{
    if (w->bad || w->cap - w->len < n) {
        w->bad = 1;
        return;
    }
    memcpy(w->p + w->len, d, n);
    w->len += n;
}
static void w_u8(wbuf *w, uint8_t v) { w_bytes(w, &v, 1); }
static void w_u16(wbuf *w, uint16_t v)
{
    uint8_t b[2] = {(uint8_t)(v >> 8), (uint8_t)v};
    w_bytes(w, b, 2);
}
static void w_u32(wbuf *w, uint32_t v)
{
    uint8_t b[4] = {(uint8_t)(v >> 24), (uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v};
    w_bytes(w, b, 4);
}
/* Text: cleaned and cut, then a u8 length and the bytes. */
static void w_text(wbuf *w, const char *s, size_t max)
{
    char clean[MPLS_MAX_TEXT + 1];
    size_t n = mpls_clean_text(s, s ? strlen(s) : 0, clean, sizeof clean, max);
    w_u8(w, (uint8_t)n);
    w_bytes(w, clean, n);
}
static void w_addr(wbuf *w, const mpls_addr *a)
{
    if (a->family != 4 && a->family != 6) {
        w->bad = 1;
        return;
    }
    w_u8(w, a->family);
    w_bytes(w, a->ip, a->family == 4 ? 4 : 16);
    w_u16(w, a->port);
}

static const uint8_t *r_bytes(rbuf *r, size_t n)
{
    const uint8_t *at;
    if (r->bad || r->len - r->pos < n) {
        r->bad = 1;
        return NULL;
    }
    at = r->p + r->pos;
    r->pos += n;
    return at;
}
static uint8_t r_u8(rbuf *r)
{
    const uint8_t *b = r_bytes(r, 1);
    return b ? b[0] : 0;
}
static uint16_t r_u16(rbuf *r)
{
    const uint8_t *b = r_bytes(r, 2);
    return b ? (uint16_t)((b[0] << 8) | b[1]) : 0;
}
static uint32_t r_u32(rbuf *r)
{
    const uint8_t *b = r_bytes(r, 4);
    return b ? ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) | ((uint32_t)b[2] << 8) | b[3] : 0;
}
static void r_copy(rbuf *r, void *out, size_t n)
{
    const uint8_t *b = r_bytes(r, n);
    if (b)
        memcpy(out, b, n);
    else
        memset(out, 0, n);
}
/* Strict: the text must already be clean (what an honest encoder sends); anything else refuses the message. */
static void r_text(rbuf *r, char *out, size_t max)
{
    uint8_t n = r_u8(r);
    const uint8_t *b;
    char clean[MPLS_MAX_TEXT + 1];

    out[0] = 0;
    if (n > max) {
        r->bad = 1;
        return;
    }
    b = r_bytes(r, n);
    if (!b)
        return;
    if (mpls_clean_text((const char *)b, n, clean, sizeof clean, max) != n || memchr(b, 0, n)) {
        r->bad = 1;
        return;
    }
    memcpy(out, b, n);
    out[n] = 0;
}
static void r_addr(rbuf *r, mpls_addr *a)
{
    memset(a, 0, sizeof *a);
    a->family = r_u8(r);
    if (a->family == 4)
        r_copy(r, a->ip, 4);
    else if (a->family == 6)
        r_copy(r, a->ip, 16);
    else
        r->bad = 1;
    a->port = r_u16(r);
    if (!a->port)
        r->bad = 1;
}

/* ---- header ---- */
size_t mpls_header_encode(const mpls_header *h, uint8_t *out, size_t size)
{
    if (size < MPLS_HEADER_BYTES)
        return 0;
    memcpy(out, mpls_magic, 4);
    out[4] = h->version;
    out[5] = h->type;
    out[6] = h->game;
    out[7] = h->flags;
    return MPLS_HEADER_BYTES;
}

int mpls_header_decode(const uint8_t *data, size_t size, mpls_header *out)
{
    if (!data || size < MPLS_HEADER_BYTES || memcmp(data, mpls_magic, 4))
        return 0;
    out->version = data[4];
    out->type = data[5];
    out->game = data[6];
    out->flags = data[7];
    return 1;
}

/* ---- inner messages ---- */
static void w_info(wbuf *w, const mpls_server_info *i, int with_build)
{
    w_u16(w, i->game_port);
    w_u32(w, i->protocol);
    w_u8(w, i->players);
    w_u8(w, i->max_players);
    w_u8(w, i->flags);
    w_text(w, i->name, MPLS_MAX_TEXT);
    w_text(w, i->map, MPLS_MAX_TEXT);
    w_text(w, i->mode, MPLS_MAX_TEXT);
    if (with_build)
        w_text(w, i->build, MPLS_MAX_BUILD);
}
static void r_info(rbuf *r, mpls_server_info *i, int with_build)
{
    memset(i, 0, sizeof *i);
    i->game_port = r_u16(r);
    i->protocol = r_u32(r);
    i->players = r_u8(r);
    i->max_players = r_u8(r);
    i->flags = r_u8(r);
    r_text(r, i->name, MPLS_MAX_TEXT);
    r_text(r, i->map, MPLS_MAX_TEXT);
    r_text(r, i->mode, MPLS_MAX_TEXT);
    if (with_build)
        r_text(r, i->build, MPLS_MAX_BUILD);
    if (!i->game_port || i->players > i->max_players)
        r->bad = 1;
}

size_t mpls_msg_encode(const mpls_msg *m, uint8_t *out, size_t size)
{
    wbuf w = {out, size, 0, 0};
    uint8_t i;

    w_u8(&w, m->type);
    switch (m->type) {
    case MPLS_MSG_HEARTBEAT:
        if (!m->u.heartbeat.info.game_port)
            return 0;
        w_info(&w, &m->u.heartbeat.info, 1);
        break;
    case MPLS_MSG_HEARTBEAT_ACK:
        w_u32(&w, m->u.heartbeat_ack.interval_ms);
        w_u32(&w, m->u.heartbeat_ack.expiry_ms);
        break;
    case MPLS_MSG_GETSERVERS:
        if (m->u.getservers.game == MPLS_GAME_ANY || m->u.getservers.game >= MPLS_GAME_COUNT)
            return 0;
        w_u32(&w, m->u.getservers.request_id);
        w_u8(&w, m->u.getservers.game);
        w_u32(&w, m->u.getservers.protocol);
        w_u8(&w, m->u.getservers.filter);
        w_u8(&w, m->u.getservers.has_cursor ? 1 : 0);
        if (m->u.getservers.has_cursor)
            w_bytes(&w, m->u.getservers.cursor, MPLS_KEY_BYTES);
        break;
    case MPLS_MSG_SERVERS: {
        size_t count_at;
        uint8_t n = 0;
        w_u32(&w, m->u.servers.request_id);
        w_u32(&w, m->u.servers.total);
        w_u8(&w, m->u.servers.more ? 1 : 0);
        w_bytes(&w, m->u.servers.cursor, MPLS_KEY_BYTES);
        count_at = w.len;
        w_u8(&w, 0);
        if (w.bad || m->u.servers.count > MPLS_SERVERS_MAX_ITEMS)
            return 0;
        for (i = 0; i < m->u.servers.count; i++) {   /* as many as fit */
            const mpls_list_item *it = &m->u.servers.item[i];
            size_t before = w.len;
            w_addr(&w, &it->addr);
            w_bytes(&w, it->pk, MPLS_KEY_BYTES);
            w_info(&w, &it->info, 0);
            if (w.bad) {
                w.bad = 0;
                w.len = before;
                break;
            }
            n++;
        }
        out[count_at] = n;
        break;
    }
    case MPLS_MSG_GETSTATUS:
        w_u32(&w, m->u.getstatus.request_id);
        break;
    case MPLS_MSG_STATUS: {
        size_t count_at;
        uint8_t n = 0;
        w_u32(&w, m->u.status.request_id);
        w_info(&w, &m->u.status.info, 1);
        count_at = w.len;
        w_u8(&w, 0);
        if (w.bad || m->u.status.player_count > MPLS_MAX_PLAYERS)
            return 0;
        for (i = 0; i < m->u.status.player_count; i++) {
            size_t before = w.len;
            w_text(&w, m->u.status.player[i].name, MPLS_MAX_PLAYER_NAME);
            w_u16(&w, (uint16_t)m->u.status.player[i].score);
            w_u16(&w, m->u.status.player[i].ping_ms);
            if (w.bad) {
                w.bad = 0;
                w.len = before;
                break;
            }
            n++;
        }
        out[count_at] = n;
        break;
    }
    case MPLS_MSG_PUNCH_REQUEST:
        w_bytes(&w, m->u.punch_request.pk, MPLS_KEY_BYTES);
        break;
    case MPLS_MSG_INTRODUCE:
        w_addr(&w, &m->u.introduce.peer);
        w_bytes(&w, m->u.introduce.pk, MPLS_KEY_BYTES);
        w_bytes(&w, m->u.introduce.token, MPLS_TOKEN_BYTES);
        break;
    case MPLS_MSG_RELAY_OPEN:
        w_bytes(&w, m->u.relay_open.pk, MPLS_KEY_BYTES);
        break;
    case MPLS_MSG_RELAY_OPENED:
        w_u32(&w, m->u.relay_opened.channel);
        w_bytes(&w, m->u.relay_opened.pk, MPLS_KEY_BYTES);
        break;
    case MPLS_MSG_RELAY_DATA:
        if (m->u.relay_data.size == 0 || m->u.relay_data.size > MPLS_RELAY_MAX_PAYLOAD)
            return 0;
        w_u32(&w, m->u.relay_data.channel);
        w_u16(&w, (uint16_t)m->u.relay_data.size);
        w_bytes(&w, m->u.relay_data.data, m->u.relay_data.size);
        break;
    case MPLS_MSG_RELAY_CLOSE:
        w_u32(&w, m->u.relay_close.channel);
        break;
    case MPLS_MSG_UNLIST:
    case MPLS_MSG_KEEPALIVE:
    case MPLS_MSG_BYE:
        break;
    case MPLS_MSG_ERROR:
        w_u16(&w, m->u.error.code);
        w_u8(&w, m->u.error.about);
        break;
    default:
        return 0;
    }
    return w.bad ? 0 : w.len;
}

int mpls_msg_decode(const uint8_t *data, size_t size, mpls_msg *m)
{
    rbuf r = {data, size, 0, 0};
    uint8_t i;

    if (!data || !m || size == 0 || size > MPLS_MAX_INNER)
        return 0;
    memset(m, 0, sizeof *m);
    m->type = r_u8(&r);
    switch (m->type) {
    case MPLS_MSG_HEARTBEAT:
        r_info(&r, &m->u.heartbeat.info, 1);
        break;
    case MPLS_MSG_HEARTBEAT_ACK:
        m->u.heartbeat_ack.interval_ms = r_u32(&r);
        m->u.heartbeat_ack.expiry_ms = r_u32(&r);
        break;
    case MPLS_MSG_GETSERVERS:
        m->u.getservers.request_id = r_u32(&r);
        m->u.getservers.game = r_u8(&r);
        m->u.getservers.protocol = r_u32(&r);
        if (m->u.getservers.game == MPLS_GAME_ANY || m->u.getservers.game >= MPLS_GAME_COUNT)
            r.bad = 1;
        m->u.getservers.filter = r_u8(&r);
        m->u.getservers.has_cursor = r_u8(&r);
        if (m->u.getservers.has_cursor > 1)
            r.bad = 1;
        else if (m->u.getservers.has_cursor)
            r_copy(&r, m->u.getservers.cursor, MPLS_KEY_BYTES);
        break;
    case MPLS_MSG_SERVERS:
        m->u.servers.request_id = r_u32(&r);
        m->u.servers.total = r_u32(&r);
        m->u.servers.more = r_u8(&r);
        r_copy(&r, m->u.servers.cursor, MPLS_KEY_BYTES);
        m->u.servers.count = r_u8(&r);
        if (m->u.servers.more > 1 || m->u.servers.count > MPLS_SERVERS_MAX_ITEMS)
            r.bad = 1;
        for (i = 0; !r.bad && i < m->u.servers.count; i++) {
            mpls_list_item *it = &m->u.servers.item[i];
            r_addr(&r, &it->addr);
            r_copy(&r, it->pk, MPLS_KEY_BYTES);
            r_info(&r, &it->info, 0);
        }
        break;
    case MPLS_MSG_GETSTATUS:
        m->u.getstatus.request_id = r_u32(&r);
        break;
    case MPLS_MSG_STATUS:
        m->u.status.request_id = r_u32(&r);
        r_info(&r, &m->u.status.info, 1);
        m->u.status.player_count = r_u8(&r);
        if (m->u.status.player_count > MPLS_MAX_PLAYERS)
            r.bad = 1;
        for (i = 0; !r.bad && i < m->u.status.player_count; i++) {
            r_text(&r, m->u.status.player[i].name, MPLS_MAX_PLAYER_NAME);
            m->u.status.player[i].score = (int16_t)r_u16(&r);
            m->u.status.player[i].ping_ms = r_u16(&r);
        }
        break;
    case MPLS_MSG_PUNCH_REQUEST:
        r_copy(&r, m->u.punch_request.pk, MPLS_KEY_BYTES);
        break;
    case MPLS_MSG_INTRODUCE:
        r_addr(&r, &m->u.introduce.peer);
        r_copy(&r, m->u.introduce.pk, MPLS_KEY_BYTES);
        r_copy(&r, m->u.introduce.token, MPLS_TOKEN_BYTES);
        break;
    case MPLS_MSG_RELAY_OPEN:
        r_copy(&r, m->u.relay_open.pk, MPLS_KEY_BYTES);
        break;
    case MPLS_MSG_RELAY_OPENED:
        m->u.relay_opened.channel = r_u32(&r);
        r_copy(&r, m->u.relay_opened.pk, MPLS_KEY_BYTES);
        break;
    case MPLS_MSG_RELAY_DATA: {
        uint16_t n;
        m->u.relay_data.channel = r_u32(&r);
        n = r_u16(&r);
        if (n == 0 || n > MPLS_RELAY_MAX_PAYLOAD)
            r.bad = 1;
        m->u.relay_data.data = r_bytes(&r, n);
        m->u.relay_data.size = n;
        break;
    }
    case MPLS_MSG_RELAY_CLOSE:
        m->u.relay_close.channel = r_u32(&r);
        break;
    case MPLS_MSG_UNLIST:
    case MPLS_MSG_KEEPALIVE:
    case MPLS_MSG_BYE:
        break;
    case MPLS_MSG_ERROR:
        m->u.error.code = r_u16(&r);
        m->u.error.about = r_u8(&r);
        break;
    default:
        return 0;
    }
    /* trailing bytes are refused too: one encoding per message */
    return !r.bad && r.pos == r.len;
}

/* ---- addresses (no inet_pton: the same code on every host, no Winsock start needed) ---- */
static int hexval(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

/* "a.b.c.d" exactly (s..e), into 4 bytes. */
static int parse_ipv4(const char *s, const char *e, uint8_t out[4])
{
    int part = 0;
    while (part < 4) {
        unsigned v = 0;
        int digits = 0;
        while (s < e && *s >= '0' && *s <= '9') {
            v = v * 10 + (unsigned)(*s++ - '0');
            if (++digits > 3 || v > 255)
                return 0;
        }
        if (!digits)
            return 0;
        out[part++] = (uint8_t)v;
        if (part < 4) {
            if (s >= e || *s != '.')
                return 0;
            s++;
        }
    }
    return s == e;
}

/* RFC 4291 text (s..e): groups of up to 4 hex digits, one "::", an IPv4 tail allowed. */
static int parse_ipv6(const char *s, const char *e, uint8_t out[16])
{
    uint16_t g[8];
    int n = 0, gap = -1;

    if (e - s >= 2 && s[0] == ':' && s[1] == ':') {
        gap = 0;
        s += 2;
    } else if (s < e && *s == ':') {
        return 0;
    }
    while (s < e) {
        const char *start = s;
        unsigned v = 0;
        int digits = 0;
        if (n >= 8)
            return 0;
        while (s < e && hexval(*s) >= 0 && digits < 5) {
            v = (v << 4) | (unsigned)hexval(*s++);
            digits++;
        }
        if (s < e && *s == '.') {   /* the IPv4 tail */
            uint8_t v4[4];
            if (n > 6 || !parse_ipv4(start, e, v4))
                return 0;
            g[n++] = (uint16_t)((v4[0] << 8) | v4[1]);
            g[n++] = (uint16_t)((v4[2] << 8) | v4[3]);
            s = e;
            break;
        }
        if (!digits || digits > 4)
            return 0;
        g[n++] = (uint16_t)v;
        if (s == e)
            break;
        if (*s != ':')
            return 0;
        s++;
        if (s < e && *s == ':') {
            if (gap >= 0)
                return 0;
            gap = n;
            s++;
        } else if (s == e) {
            return 0;   /* a trailing single colon */
        }
    }
    if (gap < 0 ? n != 8 : n > 7)
        return 0;
    memset(out, 0, 16);
    {
        int i, tail = gap < 0 ? 0 : n - gap, head = gap < 0 ? n : gap;
        for (i = 0; i < head; i++) {
            out[2 * i] = (uint8_t)(g[i] >> 8);
            out[2 * i + 1] = (uint8_t)g[i];
        }
        for (i = 0; i < tail; i++) {
            int at = 8 - tail + i;
            out[2 * at] = (uint8_t)(g[head + i] >> 8);
            out[2 * at + 1] = (uint8_t)g[head + i];
        }
    }
    return 1;
}

static int parse_port(const char *s, const char *e, uint16_t *out)
{
    unsigned v = 0;
    if (s >= e || e - s > 5)
        return 0;
    for (; s < e; s++) {
        if (*s < '0' || *s > '9')
            return 0;
        v = v * 10 + (unsigned)(*s - '0');
    }
    if (!v || v > 65535)
        return 0;
    *out = (uint16_t)v;
    return 1;
}

int mpls_addr_parse(const char *text, uint16_t default_port, mpls_addr *out)
{
    const char *e, *colon;
    mpls_addr a;

    if (!text || !out)
        return MPLS_EINVAL;
    memset(&a, 0, sizeof a);
    a.port = default_port;
    e = text + strlen(text);
    if (*text == '[') {
        const char *close = strchr(text, ']');
        if (!close || !parse_ipv6(text + 1, close, a.ip))
            return MPLS_EINVAL;
        a.family = 6;
        if (close[1] == ':') {
            if (!parse_port(close + 2, e, &a.port))
                return MPLS_EINVAL;
        } else if (close[1]) {
            return MPLS_EINVAL;
        }
    } else if ((colon = strchr(text, ':')) != NULL && strchr(colon + 1, ':')) {
        if (!parse_ipv6(text, e, a.ip))   /* bare IPv6: no port */
            return MPLS_EINVAL;
        a.family = 6;
    } else {
        const char *ip_end = colon ? colon : e;
        if (!parse_ipv4(text, ip_end, a.ip))
            return MPLS_EINVAL;
        a.family = 4;
        if (colon && !parse_port(colon + 1, e, &a.port))
            return MPLS_EINVAL;
    }
    if (!a.port)
        return MPLS_EINVAL;
    *out = a;
    return MPLS_OK;
}

size_t mpls_addr_format(const mpls_addr *a, char *out, size_t size)
{
    char buf[64];
    size_t n = 0;
    static const char hex[] = "0123456789abcdef";

    if (!out || !size)
        return 0;
    out[0] = 0;
    if (!a || (a->family != 4 && a->family != 6))
        return 0;
#define PUT(c) (buf[n++] = (char)(c))
    if (a->family == 4) {
        int i;
        for (i = 0; i < 4; i++) {
            unsigned v = a->ip[i];
            if (i)
                PUT('.');
            if (v >= 100)
                PUT('0' + v / 100);
            if (v >= 10)
                PUT('0' + v / 10 % 10);
            PUT('0' + v % 10);
        }
    } else {
        /* RFC 5952: lower case, no leading zeros, the longest run (>= 2) of zero groups as "::" */
        int g[8], i, best = -1, best_len = 0, run = 0;
        for (i = 0; i < 8; i++)
            g[i] = (a->ip[2 * i] << 8) | a->ip[2 * i + 1];
        for (i = 0; i <= 8; i++) {
            if (i < 8 && g[i] == 0) {
                run++;
            } else {
                if (run > best_len && run >= 2) {
                    best_len = run;
                    best = i - run;
                }
                run = 0;
            }
        }
        PUT('[');
        for (i = 0; i < 8; i++) {
            int shift, started = 0;
            if (i == best) {
                PUT(':');
                PUT(':');
                i += best_len - 1;
                continue;
            }
            if (i && !(best >= 0 && i == best + best_len))
                PUT(':');
            for (shift = 12; shift >= 0; shift -= 4) {
                int d = (g[i] >> shift) & 15;
                if (d || started || shift == 0) {
                    PUT(hex[d]);
                    started = 1;
                }
            }
        }
        PUT(']');
    }
    {
        char p[6];
        int k = 0;
        unsigned v = a->port;
        PUT(':');
        do {
            p[k++] = (char)('0' + v % 10);
            v /= 10;
        } while (v);
        while (k)
            PUT(p[--k]);
    }
#undef PUT
    if (n + 1 > size)
        return 0;
    memcpy(out, buf, n);
    out[n] = 0;
    return n;
}

int mpls_addr_equal(const mpls_addr *a, const mpls_addr *b)
{
    return a->family == b->family && a->port == b->port &&
           !memcmp(a->ip, b->ip, a->family == 4 ? 4 : 16);
}

int mpls_addr_from_ipv4(uint32_t ip, uint16_t port, mpls_addr *out)
{
    const uint8_t *b = (const uint8_t *)&ip;   /* already network order: bytes as they are */
    memset(out, 0, sizeof *out);
    out->family = 4;
    memcpy(out->ip, b, 4);
    out->port = port;
    return MPLS_OK;
}

/* ---- key text ---- */
size_t mpls_key_to_text(const uint8_t key[MPLS_KEY_BYTES], char *out, size_t size)
{
    static const char hex[] = "0123456789abcdef";
    size_t i;
    if (!out || size < 2 * MPLS_KEY_BYTES + 1)
        return 0;
    for (i = 0; i < MPLS_KEY_BYTES; i++) {
        out[2 * i] = hex[key[i] >> 4];
        out[2 * i + 1] = hex[key[i] & 15];
    }
    out[2 * MPLS_KEY_BYTES] = 0;
    return 2 * MPLS_KEY_BYTES;
}

int mpls_key_from_text(const char *text, uint8_t key[MPLS_KEY_BYTES])
{
    size_t i;
    if (!text || strlen(text) != 2 * MPLS_KEY_BYTES)
        return MPLS_EINVAL;
    for (i = 0; i < MPLS_KEY_BYTES; i++) {
        int hi = hexval(text[2 * i]), lo = hexval(text[2 * i + 1]);
        if (hi < 0 || lo < 0)
            return MPLS_EINVAL;
        key[i] = (uint8_t)((hi << 4) | lo);
    }
    return MPLS_OK;
}

int mpls_ban_line_parse(const char *line, size_t len, uint8_t pk[MPLS_KEY_BYTES])
{
    size_t at = 0, i;
    if (!line || !pk)
        return 0;
    while (at < len && (line[at] == ' ' || line[at] == '\t'))
        at++;
    if (len - at < 2 * MPLS_KEY_BYTES)
        return 0;   /* blank, comment or short */
    for (i = 0; i < MPLS_KEY_BYTES; i++) {
        int hi = hexval(line[at + 2 * i]), lo = hexval(line[at + 2 * i + 1]);
        if (hi < 0 || lo < 0)
            return 0;   /* '#' and anything not hex land here */
        pk[i] = (uint8_t)((hi << 4) | lo);
    }
    at += 2 * MPLS_KEY_BYTES;
    while (at < len && (line[at] == ' ' || line[at] == '\t' || line[at] == '\r' || line[at] == '\n'))
        at++;
    if (at < len && line[at] != '#')
        return 0;   /* 65 hex digits, or a key glued to other text: not a key */
    return 1;
}

int mpls_server_setting_parse(const char *text, mpls_addr *addr, uint8_t pk[MPLS_KEY_BYTES], int *pk_known)
{
    char host[96];
    const char *hash;
    size_t n;

    if (!text || !addr || !pk || !pk_known)
        return MPLS_EINVAL;
    hash = strchr(text, '#');
    n = hash ? (size_t)(hash - text) : strlen(text);
    if (n == 0 || n >= sizeof host)
        return MPLS_EINVAL;
    memcpy(host, text, n);
    host[n] = 0;
    if (mpls_addr_parse(host, MPLS_DEFAULT_PORT, addr) != MPLS_OK)
        return MPLS_EINVAL;
    *pk_known = 0;
    if (hash) {
        if (mpls_key_from_text(hash + 1, pk) != MPLS_OK)
            return MPLS_EINVAL;
        *pk_known = 1;
    }
    return MPLS_OK;
}
