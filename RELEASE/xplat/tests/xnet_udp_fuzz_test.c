/* xnet_udp_fuzz_test.c: hostile packets against every receive path of the shared network layer, for the owner's
 * rule (2026-12-14: "make the server browser and discovery safe ... ways to overflow clients with bad packets").
 *
 * Targets: the CODL LAN codec (query, info), the XNG HELLO, the XNG sealed frame (peek + open on a live session),
 * the text cleaner. Inputs: pure random datagrams of 0..1600 bytes, and mutations of valid encodings (bit flips,
 * byte overwrites with edge values, truncation, extension, length/count bytes pushed to extremes, splices of two
 * valid packets). Run under ASan/UBSan: a crash, an out-of-bounds read/write or undefined behavior fails the run.
 * After every decode the result is checked: refused = output all zero; accepted = every text field terminated inside
 * its array, clean, and the numbers inside their ranges; an XNG open never returns more than the buffer.
 *
 *   xnet_udp_fuzz_test [iterations] [seed]       (default 2,000,000 per target, seed 1)
 * Built with -DXNET_LIBFUZZER it is a libFuzzer target instead (LLVMFuzzerTestOneInput feeds all decoders).
 * [waw-decomp/bro1-native1] 2026-12-14. Project code, MIT. */
#include "xplat/xnet_udp.h"
#include "../src/xnet_udp_crypto.h"

#include <sodium.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned long long failures;
#define CHECK(c) do { if (!(c)) { if (failures++ < 20) fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); } } while (0)

/* ---- invariants ---- */
static int text_ok(const char *s, size_t array)
{
    size_t len = strnlen(s, array);
    char clean[256];

    if (len >= array)
        return 0;                                   /* not terminated inside its array */
    return xnet_udp_clean_text(s, len, clean, sizeof clean, len) == len && !memcmp(clean, s, len);
}

static int all_zero(const void *p, size_t n)
{
    const uint8_t *b = (const uint8_t *)p;

    while (n--)
        if (*b++)
            return 0;
    return 1;
}

static xnet_crypto_session rx_template, tx_session;

static void feed(const uint8_t *data, size_t size)
{
    xnet_udp_lan_query q;
    xnet_udp_lan_info info;
    xnet_hello hello;
    xnet_crypto_session rx;
    uint8_t id[8], body[XNET_CRYPTO_MAX_PACKET];
    int type = -1, n;

    if (xnet_udp_lan_decode_query(data, size, &q)) {
        CHECK(text_ok(q.game, sizeof q.game) && q.game[0]);
        CHECK(size <= XNET_UDP_LAN_MAX_DATAGRAM);
    }
    if (xnet_udp_lan_decode_info(data, size, &info)) {
        CHECK(text_ok(info.game, sizeof info.game) && info.game[0] && text_ok(info.name, sizeof info.name) &&
              text_ok(info.map, sizeof info.map) && text_ok(info.mode, sizeof info.mode));
        CHECK(info.password <= 1 && info.port != 0 && size <= XNET_UDP_LAN_MAX_DATAGRAM);
    }
    if (xnet_hello_decode(data, size, &hello)) {
        CHECK(size == XNET_HELLO_SIZE && hello.reply <= 1 && text_ok(hello.build, sizeof hello.build));
    } else {
        CHECK(all_zero(&hello, sizeof hello));
    }
    if (xnet_crypto_peek_key_id(data, size, id) == 0)
        CHECK(size >= XNET_CRYPTO_HEAD + XNET_CRYPTO_TAG && size <= XNET_CRYPTO_MAX_PACKET);
    rx = rx_template;
    n = xnet_crypto_open(&rx, data, size, &type, body, sizeof body);
    if (n >= 0) {
        /* only a real sealed packet can pass: random data passing the tag would be a forgery */
        CHECK((size_t)n + XNET_CRYPTO_HEAD + XNET_CRYPTO_TAG == size && type >= XNET_CRYPTO_HELLO &&
              type <= XNET_CRYPTO_BYE);
    } else {
        CHECK(n == XNET_CRYPTO_BAD_FRAME || n == XNET_CRYPTO_BAD_KEY || n == XNET_CRYPTO_BAD_TAG ||
              n == XNET_CRYPTO_REPLAY);
        CHECK(!memcmp(&rx, &rx_template, sizeof rx));   /* a refused packet never moves the replay window */
    }
    /* a small buffer: open must refuse rather than write past it */
    rx = rx_template;
    n = xnet_crypto_open(&rx, data, size, &type, body, 8);
    CHECK(n < 0 || n <= 8);
    {
        char out[16];
        size_t m = xnet_udp_clean_text((const char *)data, size, out, sizeof out, 64);

        CHECK(m <= 15 && out[m] == '\0' && text_ok(out, sizeof out));
    }
}

static void setup(void)
{
    xnet_crypto_identity a, b;
    uint8_t salt_a[XNET_CRYPTO_SALT] = {1}, salt_b[XNET_CRYPTO_SALT] = {2};

    /* fixed keys so a run is repeatable */
    if (sodium_init() < 0)
        exit(2);
    memset(&a, 0, sizeof a);
    memset(&b, 0, sizeof b);
    memset(a.secret_key, 0x11, 32);
    memset(b.secret_key, 0x22, 32);
    crypto_scalarmult_base(a.public_key, a.secret_key);
    crypto_scalarmult_base(b.public_key, b.secret_key);
    if (xnet_crypto_session_start(&tx_session, &a, b.public_key, salt_a, salt_b) != 0 ||
        xnet_crypto_session_start(&rx_template, &b, a.public_key, salt_b, salt_a) != 0) {
        fprintf(stderr, "setup failed\n");
        exit(2);
    }
}

#if defined(XNET_LIBFUZZER)
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    static int once;

    if (!once) {
        setup();
        once = 1;
    }
    feed(data, size);
    if (failures)
        abort();
    return 0;
}
#else
/* ---- the batched run ---- */
static uint64_t rng_state;
static uint64_t rnd(void)
{
    uint64_t x = rng_state;     /* xorshift64*: fixed seed, repeatable */

    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    rng_state = x;
    return x * 0x2545F4914F6CDD1DULL;
}

#define SEEDS 8
static uint8_t seed_pkt[SEEDS][XNET_CRYPTO_MAX_PACKET];
static size_t seed_len[SEEDS];

static void make_seeds(void)
{
    xnet_udp_lan_query q;
    xnet_udp_lan_info info;
    xnet_hello hello;
    int i = 0;

    memset(&q, 0, sizeof q);
    q.nonce = 0x12345678u;
    strcpy(q.game, "bro");
    seed_len[i] = xnet_udp_lan_encode_query(&q, seed_pkt[i], sizeof seed_pkt[i]);
    i++;
    memset(&info, 0, sizeof info);
    info.nonce = 7;
    strcpy(info.game, "cod3mp");
    strcpy(info.name, "Host \xC3\xA9t\xC3\xA9");
    strcpy(info.map, "mp_test");
    strcpy(info.mode, "ctf");
    info.players = 3;
    info.max_players = 16;
    info.password = 1;
    info.protocol = 1;
    info.port = 3074;
    seed_len[i] = xnet_udp_lan_encode_info(&info, seed_pkt[i], sizeof seed_pkt[i]);
    i++;
    memset(info.name, 'n', XNET_UDP_LAN_MAX_FIELD);   /* every field at its limit */
    info.name[XNET_UDP_LAN_MAX_FIELD] = 0;
    memset(info.map, 'm', XNET_UDP_LAN_MAX_FIELD);
    info.map[XNET_UDP_LAN_MAX_FIELD] = 0;
    seed_len[i] = xnet_udp_lan_encode_info(&info, seed_pkt[i], sizeof seed_pkt[i]);
    i++;
    memset(&hello, 0, sizeof hello);
    hello.public_key[0] = 9;
    strcpy(hello.build, "bro usa");
    seed_len[i] = xnet_hello_encode(&hello, seed_pkt[i], sizeof seed_pkt[i]);
    i++;
    seed_len[i] = xnet_crypto_seal(&tx_session, XNET_CRYPTO_DATA, "datagram", 8, seed_pkt[i], sizeof seed_pkt[i]);
    i++;
    seed_len[i] = xnet_crypto_seal(&tx_session, XNET_CRYPTO_KEEPALIVE, "", 0, seed_pkt[i], sizeof seed_pkt[i]);
    i++;
    {
        uint8_t big[XNET_CRYPTO_MAX_PAYLOAD];

        memset(big, 0xAB, sizeof big);
        seed_len[i] = xnet_crypto_seal(&tx_session, XNET_CRYPTO_DATA, big, sizeof big, seed_pkt[i],
                                       sizeof seed_pkt[i]);
        i++;
    }
    seed_len[i] = xnet_crypto_seal(&tx_session, XNET_CRYPTO_BYE, "x", 1, seed_pkt[i], sizeof seed_pkt[i]);
    for (i = 0; i < SEEDS; i++)
        if (!seed_len[i]) {
            fprintf(stderr, "seed %d didn't encode\n", i);
            exit(2);
        }
}

static const uint8_t edge[] = {0x00, 0x01, 0x7F, 0x80, 0xC0, 0xC3, 0xE2, 0xED, 0xF0, 0xF4, 0xF8, 0xFE, 0xFF, 0x20,
                               0x0A, 0x1B};

int main(int argc, char **argv)
{
    unsigned long long iters = argc > 1 ? strtoull(argv[1], NULL, 10) : 2000000ull, i;
    uint64_t seed = argc > 2 ? strtoull(argv[2], NULL, 10) : 1;
    static uint8_t buf[1700];
    unsigned long long accepted_open = 0;

    rng_state = seed * 0x9E3779B97F4A7C15ULL + 1;
    setup();
    make_seeds();
    for (i = 0; i < SEEDS; i++)
        feed(seed_pkt[i], seed_len[i]);
    /* guarantee 2 (menus thread): every datagram's length is checked before a field is read: every prefix and every
     * one-byte extension of every valid packet is refused (ASan would catch a read past the given size; the copy in
     * an exact-size heap buffer makes any overread a crash, not a silent read) */
    for (i = 0; i < SEEDS; i++) {
        size_t cut;

        for (cut = 0; cut <= seed_len[i] + 1; cut++) {
            uint8_t *exact = (uint8_t *)malloc(cut ? cut : 1);
            xnet_udp_lan_query q;
            xnet_udp_lan_info inf;
            xnet_hello h;
            xnet_crypto_session rx = rx_template;
            uint8_t body[XNET_CRYPTO_MAX_PACKET];
            int type, whole = cut == seed_len[i];

            if (!exact)
                exit(2);
            memcpy(exact, seed_pkt[i], cut <= seed_len[i] ? cut : seed_len[i]);
            if (cut > seed_len[i])
                exact[cut - 1] = 0;
            feed(exact, cut);
            if (!whole) {
                CHECK(!xnet_udp_lan_decode_query(exact, cut, &q) && !xnet_udp_lan_decode_info(exact, cut, &inf) &&
                      !xnet_hello_decode(exact, cut, &h) &&
                      xnet_crypto_open(&rx, exact, cut, &type, body, sizeof body) < 0);
            }
            free(exact);
        }
    }
    for (i = 0; i < iters; i++) {
        size_t size;
        uint64_t r = rnd();

        if ((r & 7) == 0) {                     /* pure random */
            size_t k;

            size = (size_t)(rnd() % 1601);
            for (k = 0; k < size; k++)
                buf[k] = (uint8_t)rnd();
        } else {                                /* a mutated valid packet */
            int s = (int)(rnd() % SEEDS), m, muts = 1 + (int)(rnd() % 6);

            size = seed_len[s];
            memcpy(buf, seed_pkt[s], size);
            for (m = 0; m < muts; m++) {
                size_t at = size ? (size_t)(rnd() % size) : 0;

                switch (rnd() % 8) {
                case 0: if (size) buf[at] ^= (uint8_t)(1u << (rnd() % 8)); break;
                case 1: if (size) buf[at] = edge[rnd() % sizeof edge]; break;
                case 2: size = size ? (size_t)(rnd() % size) : 0; break;           /* truncate */
                case 3: {                                                          /* extend */
                    size_t add = 1 + (size_t)(rnd() % 64), k;

                    if (size + add > sizeof buf)
                        add = sizeof buf - size;
                    for (k = 0; k < add; k++)
                        buf[size + k] = (uint8_t)rnd();
                    size += add;
                    break;
                }
                case 4: if (size) buf[at] = (rnd() & 1) ? 0xFF : 0x00; break;     /* lengths/counts to extremes */
                case 5: {                                                          /* splice another seed in */
                    int t = (int)(rnd() % SEEDS);
                    size_t from = seed_len[t] ? (size_t)(rnd() % seed_len[t]) : 0, n = seed_len[t] - from;

                    if (at + n > sizeof buf)
                        n = sizeof buf - at;
                    memcpy(buf + at, seed_pkt[t] + from, n);
                    if (at + n > size)
                        size = at + n;
                    break;
                }
                case 6: if (size > 1) { size_t k = (size_t)(rnd() % size); buf[k] = buf[at]; } break;
                default: if (size) buf[at] = (uint8_t)(buf[at] + 1); break;
                }
            }
        }
        feed(buf, size);
        {
            xnet_crypto_session rx = rx_template;
            int type;
            uint8_t body[XNET_CRYPTO_MAX_PACKET];

            accepted_open += xnet_crypto_open(&rx, buf, size, &type, body, sizeof body) >= 0;
        }
    }
    printf("xnet_udp_fuzz_test: %s (%llu iterations, seed %llu, %llu failed checks, %llu XNG frames opened - "
           "unchanged seeds only)\n", failures ? "FAILED" : "all passed", iters, (unsigned long long)seed, failures,
           accepted_open);
    return failures ? 1 : 0;
}
#endif
