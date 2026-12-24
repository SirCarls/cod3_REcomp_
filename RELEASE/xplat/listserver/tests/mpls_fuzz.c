/* mpls_fuzz.c: one fuzz harness for every MPLS parser and handler.
 *
 * The first input byte picks the target:
 *   0  mpls_msg_decode; a message it accepts must re-encode and decode to the same thing (one encoding each)
 *   1  mpls_addr_parse / mpls_server_setting_parse / mpls_key_from_text (as NUL-terminated text) and
 *      mpls_ban_line_parse (on the raw bytes, exactly sized: an over-read is an ASan error)
 *   2  the list server's mpls_node_input: the rest is a run of datagrams, each [u16 length][bytes], with time moving
 *   3  a game client's mpls_node_input (hosting and browsing), the same framing
 *   4  the server's handlers behind the crypto (mpls_fuzz_dispatch as a responder); byte 1 picks one of four
 *      sessions (two keys, two games) and, with its top bit, bans or unbans a key at run time
 *   5  the client's handlers behind the crypto (as the list server's answers)
 *   6  the client's status handler (as a host's answer)
 *   7  mpls_clean_text
 * Built two ways:
 *   - libFuzzer (clang -fsanitize=fuzzer,address,undefined): LLVMFuzzerTestOneInput.
 *   - standalone (-DMPLS_FUZZ_STANDALONE, any compiler, runs under Wine): a seeded mutation driver over built-in
 *     seeds and any files named on the command line: mpls_fuzz_run [--iterations N] [--seed S] [FILES...]
 * [mp-listserver] 2026-12-14. Project code, MIT. */
#include "mpls/mpls.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void mpls_fuzz_dispatch(mpls_node *n, int as_initiator, int purpose, const uint8_t *inner, size_t len, uint64_t now);

static mpls_node *g_server, *g_client;
static uint64_t g_now = 1000000;
static uint64_t g_sent;

static void sink(void *user, const mpls_addr *to, const uint8_t *d, size_t n)
{
    (void)user, (void)to, (void)d;
    g_sent += n;
    if (n > MPLS_MAX_DATAGRAM)
        abort();   /* the protocol's own limit: never sent bigger */
}

static void setup(void)
{
    mpls_node_config c;
    mpls_server_info info;
    if (g_server)
        return;
    if (mpls_init() != MPLS_OK)
        abort();
    memset(&c, 0, sizeof c);
    c.roles = MPLS_ROLE_MASTER | MPLS_ROLE_RELAY;
    mpls_limits_server_default(&c.limits);
    c.limits.max_sessions = 256;
    c.limits.max_relay_channels = 64;
    c.limits.packets_per_second = 1000000;   /* let the fuzzer past the rate limit */
    c.limits.handshakes_per_second = 1000000;
    mpls_keypair_generate(&c.identity);
    c.callbacks.send = sink;
    g_server = mpls_node_create(&c, g_now);

    memset(&c, 0, sizeof c);
    c.roles = MPLS_ROLE_CLIENT;
    c.game = MPLS_GAME_COD3;
    mpls_limits_client_default(&c.limits);
    c.limits.packets_per_second = 1000000;
    c.limits.handshakes_per_second = 1000000;
    mpls_keypair_generate(&c.identity);
    mpls_addr_parse("44.1.1.1:27950", 0, &c.server);
    c.callbacks.send = sink;
    g_client = mpls_node_create(&c, g_now);
    memset(&info, 0, sizeof info);
    info.game_port = 3074;
    info.max_players = 8;
    snprintf(info.name, sizeof info.name, "fuzz host");
    mpls_node_host(g_client, &info, NULL, 0, 1);
    mpls_node_browser_refresh(g_client, MPLS_GAME_COD3, 0, 0);
    if (!g_server || !g_client)
        abort();
    {   /* the client's block list holds key A0..: list pages naming it must be dropped */
        uint8_t k[32];
        memset(k, 0xA0, 32);
        mpls_node_ban(g_client, k);
    }
}

static void datagrams(mpls_node *n, const uint8_t *d, size_t size)
{
    size_t at = 0;
    while (at + 3 <= size) {
        size_t len = (size_t)((d[at] << 8) | d[at + 1]) % (MPLS_MAX_DATAGRAM + 64);
        mpls_addr from;
        memset(&from, 0, sizeof from);
        from.family = (d[at + 2] & 1) ? 6 : 4;
        from.ip[0] = 44, from.ip[3] = d[at + 2];
        from.port = (uint16_t)(1000 + (d[at + 2] & 7));
        at += 3;
        if (len > size - at)
            len = size - at;
        g_now += (d[at - 1] & 0xF0) * 50u;   /* time moves by the input's own say: timers and expiry run too */
        mpls_node_input(n, &from, d + at, len, g_now);
        mpls_node_update(n, g_now);
        at += len;
    }
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    char text[300];
    if (size < 1)
        return 0;
    setup();
    switch (data[0] % 8) {
    case 0: {
        static mpls_msg m, m2;
        uint8_t again[MPLS_MAX_INNER];
        size_t len;
        if (mpls_msg_decode(data + 1, size - 1, &m)) {
            len = mpls_msg_encode(&m, again, sizeof again);
            /* the encoder may only take fewer items when cutting, never different bytes */
            if (len != size - 1 || memcmp(again, data + 1, len))
                if (m.type != MPLS_MSG_SERVERS && m.type != MPLS_MSG_STATUS)
                    abort();
            if (len && !mpls_msg_decode(again, len, &m2))
                abort();
        }
        break;
    }
    case 1: {
        mpls_addr a;
        uint8_t pk[32];
        int known;
        size_t n = size - 1 < sizeof text - 1 ? size - 1 : sizeof text - 1;
        memcpy(text, data + 1, n);
        text[n] = 0;
        if (mpls_addr_parse(text, 27950, &a) == MPLS_OK) {
            char out[64], back[64];
            mpls_addr b;
            mpls_addr_format(&a, out, sizeof out);
            if (mpls_addr_parse(out, 1, &b) != MPLS_OK || !mpls_addr_equal(&a, &b))
                abort();   /* what we print we must read back the same */
            mpls_addr_format(&b, back, sizeof back);
            if (strcmp(out, back))
                abort();
        }
        mpls_server_setting_parse(text, &a, pk, &known);
        mpls_key_from_text(text, pk);
        if (mpls_ban_line_parse((const char *)data + 1, size - 1, pk) == 1 && size - 1 < 64)
            abort();   /* a key needs 64 hex digits */
        break;
    }
    case 2:
        datagrams(g_server, data + 1, size - 1);
        break;
    case 3:
        datagrams(g_client, data + 1, size - 1);
        break;
    case 4:
        if (size > 2) {
            if (data[1] & 0x80) {   /* the operator bans or unbans one of the two keys in between */
                uint8_t k[32];
                memset(k, 0xA0 + ((data[1] >> 1) & 1), 32);
                if (data[1] & 0x40)
                    mpls_node_unban(g_server, k);
                else
                    mpls_node_ban(g_server, k);
            }
            mpls_fuzz_dispatch(g_server, 0, data[1] & 3, data + 2, size - 2, g_now += 10);
            {
                mpls_stats st;
                mpls_node_stats(g_server, &st);
                if (st.listings > 16384u)
                    abort();
            }
        }
        mpls_node_update(g_server, g_now);
        break;
    case 5:
        if (size > 1)
            mpls_fuzz_dispatch(g_client, 1, 1, data + 1, size - 1, g_now += 10);
        mpls_node_update(g_client, g_now);
        break;
    case 6:
        if (size > 1)
            mpls_fuzz_dispatch(g_client, 1, 2, data + 1, size - 1, g_now += 10);
        break;
    case 7: {
        char out[MPLS_MAX_TEXT + 1];
        size_t n = mpls_clean_text((const char *)data + 1, size - 1, out, sizeof out, data[0] % MPLS_MAX_TEXT);
        if (n > MPLS_MAX_TEXT || out[n] != 0 || strlen(out) != n)
            abort();
        break;
    }
    }
    return 0;
}

#ifdef MPLS_FUZZ_STANDALONE
/* ---- the standalone mutation driver (Linux and Wine) ---- */
static uint64_t rng_state;
static uint32_t rnd(void)
{   /* splitmix64 */
    uint64_t z = (rng_state += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return (uint32_t)((z ^ (z >> 31)) >> 32);
}

#define MAXSEED 128
static uint8_t seeds[MAXSEED][1400];
static size_t seed_len[MAXSEED];
static int nseeds;

static void add_seed(uint8_t target, const uint8_t *d, size_t n)
{
    if (nseeds >= MAXSEED || n + 1 > sizeof seeds[0])
        return;
    seeds[nseeds][0] = target;
    memcpy(seeds[nseeds] + 1, d, n);
    seed_len[nseeds++] = n + 1;
}

static void builtin_seeds(void)
{
    static mpls_msg m;
    uint8_t buf[MPLS_MAX_INNER];
    size_t n;
    static const uint8_t types[] = {MPLS_MSG_HEARTBEAT, MPLS_MSG_HEARTBEAT_ACK, MPLS_MSG_GETSERVERS, MPLS_MSG_SERVERS,
                                    MPLS_MSG_GETSTATUS, MPLS_MSG_STATUS, MPLS_MSG_PUNCH_REQUEST, MPLS_MSG_INTRODUCE,
                                    MPLS_MSG_RELAY_OPEN, MPLS_MSG_RELAY_OPENED, MPLS_MSG_RELAY_DATA,
                                    MPLS_MSG_RELAY_CLOSE, MPLS_MSG_KEEPALIVE, MPLS_MSG_BYE, MPLS_MSG_ERROR,
                                    MPLS_MSG_UNLIST};
    size_t t;
    static const uint8_t payload[40] = {1};
    for (t = 0; t < sizeof types; t++) {
        memset(&m, 0, sizeof m);
        m.type = types[t];
        m.u.heartbeat.info.game_port = 3074;   /* also the STATUS info's: the union shares the start */
        m.u.heartbeat.info.max_players = 4;
        snprintf(m.u.heartbeat.info.name, 65, "seed");
        if (m.type == MPLS_MSG_STATUS) {
            m.u.status.info.game_port = 3074;
            m.u.status.info.max_players = 4;
            m.u.status.player_count = 1;
            snprintf(m.u.status.player[0].name, 33, "p");
        }
        if (m.type == MPLS_MSG_SERVERS) {
            m.u.servers.count = 2;
            m.u.servers.more = 1;
            mpls_addr_parse("44.2.2.2:5000", 0, &m.u.servers.item[0].addr);
            mpls_addr_parse("[2001:4860::1]:5000", 0, &m.u.servers.item[1].addr);
            m.u.servers.item[0].info.game_port = m.u.servers.item[1].info.game_port = 3074;
        }
        if (m.type == MPLS_MSG_INTRODUCE)
            mpls_addr_parse("44.2.2.2:5000", 0, &m.u.introduce.peer);
        if (m.type == MPLS_MSG_GETSERVERS)
            m.u.getservers.game = MPLS_GAME_COD3;
        if (m.type == MPLS_MSG_RELAY_DATA) {
            m.u.relay_data.channel = 1;
            m.u.relay_data.data = payload;
            m.u.relay_data.size = sizeof payload;
        }
        n = mpls_msg_encode(&m, buf, sizeof buf);
        if (!n)
            continue;
        add_seed(0, buf, n);
        {   /* target 4 has a session-picking byte first */
            uint8_t t4[MPLS_MAX_INNER + 1];
            t4[0] = (uint8_t)t;   /* each of the four sessions, and now and then a ban (t | 0x80) */
            if (t % 5 == 4)
                t4[0] |= 0x80;
            memcpy(t4 + 1, buf, n);
            add_seed(4, t4, n + 1);
        }
        add_seed(5, buf, n);
        add_seed(6, buf, n);
        if (m.type == MPLS_MSG_SERVERS) {   /* a page naming the client's blocked key */
            memset(m.u.servers.item[0].pk, 0xA0, 32);
            n = mpls_msg_encode(&m, buf, sizeof buf);
            if (n)
                add_seed(5, buf, n);
        }
    }
    {   /* text seeds: their own lengths, never a hand-counted one */
        static const char *const texts[] = {"[2001:db8::1]:27950",
            "44.1.1.1:27950#00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff",
            "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff  # banned\r\n"};
        size_t k;
        for (k = 0; k < sizeof texts / sizeof texts[0]; k++)
            add_seed(1, (const uint8_t *)texts[k], strlen(texts[k]));
        add_seed(7, (const uint8_t *)"Name \xe2\x80\xae\x01 \xc3\xa9", strlen("Name \xe2\x80\xae\x01 \xc3\xa9"));
    }
    {   /* framed outer packets: a HELLO, an INIT-sized and a sealed-sized one */
        uint8_t f[300];
        memset(f, 0, sizeof f);
        f[0] = 0, f[1] = 96, f[2] = 0;
        memcpy(f + 3, "MPLS\x01\x01\x01\x00", 8);
        add_seed(2, f, 99);
        add_seed(3, f, 99);
        f[1] = 160;
        f[8] = MPLS_PKT_INIT;
        add_seed(2, f, 163);
        f[1] = 60;
        f[8] = MPLS_PKT_SEALED;
        add_seed(2, f, 63);
        add_seed(3, f, 63);
        f[8] = MPLS_PKT_CHALLENGE;
        f[1] = 68;
        add_seed(3, f, 71);
    }
}

static size_t mutate(uint8_t *d, size_t n, size_t cap)
{
    int k, rounds = 1 + (int)(rnd() % 8);
    for (k = 0; k < rounds; k++) {
        uint32_t r = rnd(), at = n ? rnd() % (uint32_t)n : 0;
        switch (r % 8) {
        case 0: if (n) d[at] ^= (uint8_t)(1u << (rnd() % 8)); break;            /* bit flip */
        case 1: if (n) d[at] = (uint8_t)rnd(); break;                          /* random byte */
        case 2: if (n) d[at] = (uint8_t)((r >> 8) & 1 ? 0xFF : 0x00); break;   /* edge values */
        case 3: if (n > 1) n = 1 + rnd() % (uint32_t)(n - 1); break;           /* truncate */
        case 4: if (n < cap) { memmove(d + at + 1, d + at, n - at); d[at] = (uint8_t)rnd(); n++; } break;
        case 5: if (n > 1) { memmove(d + at, d + at + 1, n - at - 1); n--; } break;
        case 6: if (n && n + 16 < cap) { uint32_t len = 1 + rnd() % 16; memset(d + n, (int)rnd(), len); n += len; } break;
        case 7: if (n > 1) { d[at] = (uint8_t)(d[at] + 1 - (int)(rnd() % 3)); } break;   /* off-by-one numbers */
        }
    }
    if (n && rnd() % 4 == 0)
        d[0] = seeds[rnd() % (uint32_t)nseeds][0];   /* keep the target mostly */
    return n;
}

/* The CoD3 lane's CODM bad-packet run, ported (native1201 xnet_list_loop_test.c fuzz_checks, 2026-12-15): the same
 * 32-bit LCG and seed 0xC0D3, 300,000 datagrams of 0..599 bytes. Odd rounds: a valid MPLS message (one of each type,
 * in turn) with 3 bytes changed; even rounds: random bytes, every other one behind a valid "MPLS" v1 header of a real
 * outer type. Each goes into every decoder and into both nodes, raw and behind the crypto, from 256 sources. Checks:
 * no page over 24 items or 32 players, nothing sent over 1200 bytes (sink), tables within their limits. */
static void codm_lcg(void)
{
    static const uint8_t outer[] = {MPLS_PKT_HELLO, MPLS_PKT_CHALLENGE, MPLS_PKT_INIT, MPLS_PKT_ACCEPT,
                                    MPLS_PKT_PUNCH, MPLS_PKT_VERSION, MPLS_PKT_SEALED};
    static mpls_msg m;
    uint8_t buf[600], pk[32];
    uint32_t r = 0xC0D3u;
    int round, bases[MAXSEED], nbases = 0, k;
    mpls_stats st;
    for (k = 0; k < nseeds; k++)
        if (seeds[k][0] == 0 && seed_len[k] > 1 && seed_len[k] - 1 <= sizeof buf)
            bases[nbases++] = k;
    if (!nbases)
        abort();
    for (round = 0; round < 300000; ++round) {
        size_t n;
        mpls_addr from;
        r = r * 1664525u + 1013904223u;
        n = (r >> 8) % sizeof buf;
        if (round & 1) {   /* a valid message with a few bytes changed */
            int b = bases[(round >> 1) % nbases];
            n = seed_len[b] - 1;
            memcpy(buf, seeds[b] + 1, n);
            for (k = 0; k < 3; ++k) {
                r = r * 1664525u + 1013904223u;
                buf[(r >> 9) % n] ^= (uint8_t)(r >> 24);
            }
        } else {
            size_t i;
            for (i = 0; i < n; ++i) {
                r = r * 1664525u + 1013904223u;
                buf[i] = (uint8_t)(r >> 24);
            }
            if (n >= 8 && (round & 2)) {
                memcpy(buf, "MPLS", 4);
                buf[4] = MPLS_VERSION;
                buf[5] = outer[(r >> 3) % sizeof outer];
                buf[6] = (uint8_t)((r >> 11) % MPLS_GAME_COUNT);
                buf[7] = 0;
            }
        }
        if (mpls_msg_decode(buf, n, &m)) {
            if (m.type == MPLS_MSG_SERVERS && m.u.servers.count > MPLS_SERVERS_MAX_ITEMS)
                abort();
            if (m.type == MPLS_MSG_STATUS && m.u.status.player_count > MPLS_MAX_PLAYERS)
                abort();
        }
        {
            mpls_header h;
            char out[MPLS_MAX_TEXT + 1];
            (void)mpls_header_decode(buf, n, &h);
            (void)mpls_clean_text((const char *)buf, n, out, sizeof out, MPLS_MAX_TEXT);
            (void)mpls_ban_line_parse((const char *)buf, n, pk);
        }
        memset(&from, 0, sizeof from);
        from.family = 4;
        from.ip[0] = 10, from.ip[3] = (uint8_t)(r & 0xFFu);
        from.port = (uint16_t)(1 + (r >> 16) % 60000);
        g_now += 1;
        mpls_node_input(g_server, &from, buf, n, g_now);
        mpls_node_input(g_client, &from, buf, n, g_now);
        if (n) {
            mpls_fuzz_dispatch(g_server, 0, round & 3, buf, n, g_now);
            mpls_fuzz_dispatch(g_client, 1, 1 + (round & 1), buf, n, g_now);
        }
        if ((round & 63) == 0) {
            mpls_node_update(g_server, g_now);
            mpls_node_update(g_client, g_now);
        }
    }
    mpls_node_stats(g_server, &st);
    if (st.listings > 16384u || st.sessions > 256u)
        abort();
    printf("codm-lcg: 300000 datagrams (seed 0xC0D3), 0 crashes\n");
    fflush(stdout);
}

int main(int argc, char **argv)
{
    long long iterations = 1000000, i;
    int a;
    uint8_t buf[1600];
    unsigned long long seed = 0x5EED;
    rng_state = seed;
    for (a = 1; a < argc; a++) {
        if (!strcmp(argv[a], "--iterations") && a + 1 < argc)
            iterations = atoll(argv[++a]);
        else if (!strcmp(argv[a], "--write-seeds") && a + 1 < argc)
            a++;
        else if (!strcmp(argv[a], "--seed") && a + 1 < argc)
            rng_state = seed = (unsigned long long)atoll(argv[++a]);
        else {   /* a corpus file */
            FILE *f = fopen(argv[a], "rb");
            if (f && nseeds < MAXSEED) {
                seed_len[nseeds] = fread(seeds[nseeds], 1, sizeof seeds[0], f);
                if (seed_len[nseeds])
                    nseeds++;
            }
            if (f)
                fclose(f);
        }
    }
    builtin_seeds();
    for (a = 1; a < argc; a++)   /* --write-seeds DIR: the built-in seeds as files (a libFuzzer corpus to start) */
        if (!strcmp(argv[a], "--write-seeds") && a + 1 < argc) {
            for (i = 0; i < nseeds; i++) {
                char path[512];
                FILE *f;
                snprintf(path, sizeof path, "%s/seed-%02d", argv[a + 1], (int)i);
                f = fopen(path, "wb");
                if (f) {
                    fwrite(seeds[i], 1, seed_len[i], f);
                    fclose(f);
                }
            }
            return 0;
        }
    setup();
    codm_lcg();
    for (i = 0; i < nseeds; i++)
        LLVMFuzzerTestOneInput(seeds[i], seed_len[i]);
    for (i = 0; i < iterations; i++) {
        int s = (int)(rnd() % (uint32_t)nseeds);
        size_t n = seed_len[s];
        memcpy(buf, seeds[s], n);
        n = mutate(buf, n, sizeof buf - 32);
        if (rnd() % 64 == 0) {   /* now and then, pure noise of any size */
            n = rnd() % 1400;
            for (a = 0; a < (int)n; a++)
                buf[a] = (uint8_t)rnd();
        }
        LLVMFuzzerTestOneInput(buf, n);
        if (i % 200000 == 0)
            fprintf(stderr, "mpls_fuzz_run: %lld/%lld\n", i, iterations);
    }
    printf("mpls_fuzz_run: %lld inputs, 0 crashes (seed %llu), bytes sent by handlers %llu\n", iterations,
           seed, (unsigned long long)g_sent);
    return 0;
}
#endif
