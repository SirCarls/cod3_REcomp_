/* xnet_udp_lan.c: the project's one LAN query/info codec, its per-sender reply limit and the untrusted-text cleaner
 * (xnet_udp.h). Pure C11, no sockets and no allocation, so every game and the menus share it and it is tested alone
 * (tests/xnet_udp_lan_test.c).
 *
 * [waw-decomp/bro1-native1] 2026-12-14: moved here as C from the menus thread's draft (pcmenus/kit1 menukit_pc.cpp,
 * namespace lan: EncodeQuery, EncodeInfo, DecodeQuery, DecodeInfo, ReplyLimit, CleanText), same wire format and the
 * same rules, so their copy can go. Project code, MIT. */
#include "xplat/xnet_udp.h"

#include <string.h>

static const uint8_t lan_magic[4] = {'C', 'O', 'D', 'L'};
enum { LAN_TYPE_QUERY = 1, LAN_TYPE_INFO = 2, LAN_HEAD = 10 };

/* One UTF-8 character at `at`: its length (1-4), or 0 for a bad, overlong or surrogate sequence. */
static size_t utf8_char(const uint8_t *s, size_t size, size_t at, uint32_t *code_point)
{
    size_t length, i;
    uint32_t value, least;
    uint8_t b0;

    if (at >= size)
        return 0;
    b0 = s[at];
    if (b0 < 0x80) {
        *code_point = b0;
        return 1;
    }
    if ((b0 & 0xE0) == 0xC0)
        length = 2, value = b0 & 0x1Fu, least = 0x80;
    else if ((b0 & 0xF0) == 0xE0)
        length = 3, value = b0 & 0x0Fu, least = 0x800;
    else if ((b0 & 0xF8) == 0xF0)
        length = 4, value = b0 & 0x07u, least = 0x10000;
    else
        return 0;
    if (at + length > size)
        return 0;
    for (i = 1; i < length; i++) {
        uint8_t b = s[at + i];

        if ((b & 0xC0) != 0x80)
            return 0;
        value = (value << 6) | (b & 0x3Fu);
    }
    if (value < least || value > 0x10FFFF || (value >= 0xD800 && value <= 0xDFFF))
        return 0;
    *code_point = value;
    return length;
}

static int printable(uint32_t c)
{
    return c >= 0x20 && c != 0x7F && !(c >= 0x80 && c < 0xA0);
}

size_t xnet_udp_clean_text(const char *in, size_t in_size, char *out, size_t out_size, size_t max_bytes)
{
    const uint8_t *s = (const uint8_t *)in;
    size_t at = 0, n_out = 0;

    if (out_size == 0)
        return 0;
    if (max_bytes > out_size - 1)
        max_bytes = out_size - 1;
    while (at < in_size) {
        uint32_t c = 0;
        size_t n = utf8_char(s, in_size, at, &c);

        if (n == 0) {
            at++;               /* skip a bad byte */
            continue;
        }
        if (printable(c)) {
            if (n_out + n > max_bytes)
                break;
            memcpy(out + n_out, in + at, n);
            n_out += n;
        }
        at += n;
    }
    out[n_out] = '\0';
    return n_out;
}

/* ---- writing ---- */
typedef struct lan_writer {
    uint8_t *out;
    size_t size, at;
    int ok;
} lan_writer;

static void put_u8(lan_writer *w, uint8_t v)
{
    if (w->at + 1 > w->size) {
        w->ok = 0;
        return;
    }
    w->out[w->at++] = v;
}

static void put_u16(lan_writer *w, uint16_t v)
{
    put_u8(w, (uint8_t)(v & 0xFF));
    put_u8(w, (uint8_t)(v >> 8));
}

static void put_u32(lan_writer *w, uint32_t v)
{
    int i;

    for (i = 0; i < 4; i++)
        put_u8(w, (uint8_t)((v >> (8 * i)) & 0xFF));
}

static void put_text(lan_writer *w, const char *text)
{
    char clean[XNET_UDP_LAN_MAX_FIELD + 1];
    size_t n = xnet_udp_clean_text(text, strlen(text), clean, sizeof clean, XNET_UDP_LAN_MAX_FIELD), i;

    put_u8(w, (uint8_t)n);
    for (i = 0; i < n; i++)
        put_u8(w, (uint8_t)clean[i]);
}

static void put_head(lan_writer *w, uint8_t type, uint32_t nonce)
{
    int i;

    for (i = 0; i < 4; i++)
        put_u8(w, lan_magic[i]);
    put_u8(w, XNET_UDP_LAN_VERSION);
    put_u8(w, type);
    put_u32(w, nonce);
}

static size_t writer_end(const lan_writer *w)
{
    return w->ok && w->at <= XNET_UDP_LAN_MAX_DATAGRAM ? w->at : 0;
}

size_t xnet_udp_lan_encode_query(const xnet_udp_lan_query *query, uint8_t *out, size_t size)
{
    lan_writer w = {out, size, 0, 1};

    put_head(&w, LAN_TYPE_QUERY, query->nonce);
    put_text(&w, query->game);
    while (w.ok && w.at < XNET_UDP_LAN_QUERY_SIZE)
        put_u8(&w, 0);      /* padding: the reply can't be bigger than this */
    return writer_end(&w);
}

size_t xnet_udp_lan_encode_info(const xnet_udp_lan_info *info, uint8_t *out, size_t size)
{
    lan_writer w = {out, size, 0, 1};

    put_head(&w, LAN_TYPE_INFO, info->nonce);
    put_text(&w, info->game);
    put_text(&w, info->name);
    put_text(&w, info->map);
    put_text(&w, info->mode);
    put_u8(&w, info->players);
    put_u8(&w, info->max_players);
    put_u8(&w, info->password ? 1 : 0);
    put_u32(&w, info->protocol);
    put_u16(&w, info->port);
    return writer_end(&w);
}

/* ---- reading: nothing trusts the bytes ---- */
typedef struct lan_reader {
    const uint8_t *d;
    size_t size, at;
    int ok;
} lan_reader;

static uint8_t get_u8(lan_reader *r)
{
    if (r->at + 1 > r->size) {
        r->ok = 0;
        return 0;
    }
    return r->d[r->at++];
}

static uint16_t get_u16(lan_reader *r)
{
    uint16_t lo = get_u8(r), hi = get_u8(r);

    return (uint16_t)(lo | (hi << 8));
}

static uint32_t get_u32(lan_reader *r)
{
    uint32_t v = 0;
    int i;

    for (i = 0; i < 4; i++)
        v |= (uint32_t)get_u8(r) << (8 * i);
    return v;
}

/* A text field: refused whole (ok = 0) when it is too long, runs past the end, or isn't clean already (bad UTF-8 or
 * a control character), so what decodes is exactly what was sent. */
static void get_text(lan_reader *r, char out[XNET_UDP_LAN_MAX_FIELD + 1])
{
    size_t n = get_u8(r), cleaned;

    out[0] = '\0';
    if (!r->ok || n > XNET_UDP_LAN_MAX_FIELD || r->at + n > r->size) {
        r->ok = 0;
        return;
    }
    cleaned = xnet_udp_clean_text((const char *)r->d + r->at, n, out, XNET_UDP_LAN_MAX_FIELD + 1,
                                  XNET_UDP_LAN_MAX_FIELD);
    if (cleaned != n || memchr(r->d + r->at, 0, n))
        r->ok = 0;
    r->at += n;
}

static int read_head(lan_reader *r, uint8_t type, uint32_t *nonce)
{
    if (r->size < LAN_HEAD || r->size > XNET_UDP_LAN_MAX_DATAGRAM || memcmp(r->d, lan_magic, 4) != 0)
        return 0;
    r->at = 4;
    if (get_u8(r) != XNET_UDP_LAN_VERSION || get_u8(r) != type)
        return 0;
    *nonce = get_u32(r);
    return r->ok;
}

int xnet_udp_lan_decode_query(const uint8_t *data, size_t size, xnet_udp_lan_query *out)
{
    lan_reader r = {data, size, 0, 1};
    xnet_udp_lan_query q;

    memset(&q, 0, sizeof q);
    if (!read_head(&r, LAN_TYPE_QUERY, &q.nonce))
        return 0;
    if (size != XNET_UDP_LAN_QUERY_SIZE)
        return 0;           /* exactly the padded size: a short query would get a bigger answer */
    get_text(&r, q.game);
    if (!r.ok || !q.game[0])
        return 0;
    for (; r.at < size; r.at++)
        if (r.d[r.at])
            return 0;       /* padding is zeros only */
    *out = q;
    return 1;
}

int xnet_udp_lan_decode_info(const uint8_t *data, size_t size, xnet_udp_lan_info *out)
{
    lan_reader r = {data, size, 0, 1};
    xnet_udp_lan_info i;
    uint8_t flags;

    memset(&i, 0, sizeof i);
    if (!read_head(&r, LAN_TYPE_INFO, &i.nonce))
        return 0;
    get_text(&r, i.game);
    get_text(&r, i.name);
    get_text(&r, i.map);
    get_text(&r, i.mode);
    i.players = get_u8(&r);
    i.max_players = get_u8(&r);
    flags = get_u8(&r);
    i.protocol = get_u32(&r);
    i.port = get_u16(&r);
    if (!r.ok || r.at != size || !i.game[0] || flags > 1 || i.port == 0)
        return 0;
    i.password = flags;
    *out = i;
    return 1;
}

/* ---- the reply limit ---- */
void xnet_udp_reply_limit_init(xnet_udp_reply_limit *limit)
{
    memset(limit, 0, sizeof *limit);
}

int xnet_udp_reply_limit_allow(xnet_udp_reply_limit *limit, const char *from, uint64_t now_ms)
{
    int i, kept;

    for (i = 0; i < limit->used; i++) {
        if (strncmp(limit->entry[i].from, from, sizeof limit->entry[i].from) != 0)
            continue;
        if (now_ms - limit->entry[i].window_ms >= 1000) {
            limit->entry[i].window_ms = now_ms;
            limit->entry[i].count = 0;
        }
        if (limit->entry[i].count >= XNET_UDP_LAN_REPLIES_PER_SECOND)
            return 0;
        limit->entry[i].count++;
        return 1;
    }
    if (limit->used >= XNET_UDP_LAN_MAX_TRACKED) {
        /* drop the senders whose second is over; when every one is still fresh, answer nobody new this second */
        for (i = 0, kept = 0; i < limit->used; i++)
            if (now_ms - limit->entry[i].window_ms < 1000)
                limit->entry[kept++] = limit->entry[i];
        limit->used = kept;
        if (limit->used >= XNET_UDP_LAN_MAX_TRACKED)
            return 0;
    }
    i = limit->used++;
    strncpy(limit->entry[i].from, from, sizeof limit->entry[i].from - 1);
    limit->entry[i].from[sizeof limit->entry[i].from - 1] = '\0';
    limit->entry[i].window_ms = now_ms;
    limit->entry[i].count = 1;
    return 1;
}
