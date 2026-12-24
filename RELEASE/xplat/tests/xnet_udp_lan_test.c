/* xnet_udp_lan_test.c: the LAN codec, reply limit and text cleaner (src/xnet_udp_lan.c). The menus thread's TestLan
 * cases (pcmenus/kit1 menukit_pc_selftest.cpp), moved with the codec, plus a few for the C buffers. Build with
 * -fsanitize=address,undefined: nothing may read past a datagram. Exit 0 = all passed.
 * [waw-decomp/bro1-native1] 2026-12-14 */
#include "xplat/xnet_udp.h"

#include <stdio.h>
#include <string.h>

static int failures;
#define CHECK(c) do { if (!(c)) { failures++; fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); } } while (0)

int main(void)
{
    uint8_t qd[XNET_UDP_LAN_MAX_DATAGRAM], id[XNET_UDP_LAN_MAX_DATAGRAM], bad[XNET_UDP_LAN_MAX_DATAGRAM + 8];
    xnet_udp_lan_query q = {0}, q2, junkq;
    xnet_udp_lan_info i = {0}, i2, junk;
    size_t qn, in, n, at;
    uint32_t seed = 12345;
    int round, k, allowed, fresh;
    static xnet_udp_reply_limit limit, crowd;
    char text[16], from[32];

    q.nonce = 0xDEADBEEFu;
    strcpy(q.game, "cod3mp");
    qn = xnet_udp_lan_encode_query(&q, qd, sizeof qd);
    CHECK(qn > 0 && xnet_udp_lan_decode_query(qd, qn, &q2) && q2.nonce == q.nonce && !strcmp(q2.game, "cod3mp"));

    i.nonce = 42;
    strcpy(i.game, "waw");
    strcpy(i.name, "A host's server");
    strcpy(i.map, "mp_castle");
    strcpy(i.mode, "tdm");
    i.players = 3;
    i.max_players = 18;
    i.password = 1;
    i.protocol = 0x01020304u;
    i.port = 28960;
    in = xnet_udp_lan_encode_info(&i, id, sizeof id);
    CHECK(in > 0 && in <= XNET_UDP_LAN_MAX_DATAGRAM);
    CHECK(xnet_udp_lan_decode_info(id, in, &i2) && i2.nonce == 42 && !strcmp(i2.game, "waw") &&
          !strcmp(i2.name, i.name) && !strcmp(i2.map, i.map));
    CHECK(!strcmp(i2.mode, "tdm") && i2.players == 3 && i2.max_players == 18 && i2.password &&
          i2.protocol == 0x01020304u && i2.port == 28960);

    /* every cut of a good datagram, the wrong type, one byte too many, and each changed head byte are refused */
    for (n = 0; n < in; n++)
        CHECK(!xnet_udp_lan_decode_info(id, n, &junk));
    for (n = 0; n < qn; n++)
        CHECK(!xnet_udp_lan_decode_query(qd, n, &junkq));
    memcpy(bad, id, in);
    bad[in] = 'x';
    CHECK(!xnet_udp_lan_decode_info(bad, in + 1, &junk));
    memcpy(bad, qd, qn);
    bad[qn] = 'x';
    CHECK(!xnet_udp_lan_decode_query(bad, qn + 1, &junkq));
    CHECK(!xnet_udp_lan_decode_info(qd, qn, &junk) && !xnet_udp_lan_decode_query(id, in, &junkq));
    for (at = 0; at < 6; at++) {
        memcpy(bad, id, in);
        bad[at] ^= 0x55;
        CHECK(!xnet_udp_lan_decode_info(bad, in, &junk));
    }
    /* mutated datagrams: never crash, never accept bad text */
    for (round = 0; round < 20000; round++) {
        xnet_udp_lan_info out;

        memcpy(bad, id, in);
        for (k = 0; k < 3; k++) {
            seed = seed * 1664525u + 1013904223u;
            bad[10 + (seed >> 8) % (in - 10)] = (uint8_t)(seed >> 24);
        }
        if (xnet_udp_lan_decode_info(bad, in, &out)) {
            CHECK(out.game[0] && strlen(out.name) <= 64 && out.port != 0);
            for (n = 0; out.name[n]; n++)
                CHECK((unsigned char)out.name[n] >= 0x20 && out.name[n] != 0x7F);
        }
    }
    memset(bad, 'A', sizeof bad);
    CHECK(!xnet_udp_lan_decode_info(bad, XNET_UDP_LAN_MAX_DATAGRAM + 1, &junk));
    memcpy(bad, qd, qn);
    bad[11] = '\n';     /* a control character inside the game text */
    CHECK(!xnet_udp_lan_decode_query(bad, qn, &junkq));
    CHECK(xnet_udp_lan_encode_query(&q, qd, 5) == 0);   /* too small a buffer: nothing */

    /* no amplification (2026-12-15, list-server audit): the query is padded to XNET_UDP_LAN_QUERY_SIZE, and the
     * biggest possible answer (every text at its longest) is no bigger */
    {
        xnet_udp_lan_info big;
        uint8_t bd[XNET_UDP_LAN_MAX_DATAGRAM];
        size_t bn;

        CHECK(qn == XNET_UDP_LAN_QUERY_SIZE);
        memset(&big, 0, sizeof big);
        memset(big.game, 'g', 64);
        memset(big.name, 'n', 64);
        memset(big.map, 'm', 64);
        memset(big.mode, 'o', 64);
        big.port = 1;
        bn = xnet_udp_lan_encode_info(&big, bd, sizeof bd);
        CHECK(bn > 0 && bn <= qn);
        memcpy(bad, qd, qn);
        bad[qn - 1] = 1;                /* padding that isn't zero */
        CHECK(!xnet_udp_lan_decode_query(bad, qn, &junkq));
        CHECK(!xnet_udp_lan_decode_query(qd, 10 + 1 + strlen(q.game), &junkq));   /* the old unpadded query */
    }

    /* the cleaner: control characters and bad UTF-8 go, a cut never splits a character */
    CHECK(xnet_udp_clean_text("a\nb\x7f" "c", 5, text, sizeof text, 64) == 3 && !strcmp(text, "abc"));
    CHECK(xnet_udp_clean_text("\xc3\xa9\xc3\xa9", 4, text, sizeof text, 3) == 2 && !strcmp(text, "\xc3\xa9"));
    CHECK(xnet_udp_clean_text("\xc0\xaf" "x", 3, text, sizeof text, 64) == 1 && !strcmp(text, "x"));

    /* the reply limit */
    xnet_udp_reply_limit_init(&limit);
    for (k = 0, allowed = 0; k < 100; k++)
        allowed += xnet_udp_reply_limit_allow(&limit, "10.0.0.5", 100 + (uint64_t)k);
    CHECK(allowed == XNET_UDP_LAN_REPLIES_PER_SECOND);
    CHECK(xnet_udp_reply_limit_allow(&limit, "10.0.0.6", 150) && xnet_udp_reply_limit_allow(&limit, "10.0.0.5", 1100));
    xnet_udp_reply_limit_init(&crowd);
    for (k = 0, fresh = 0; k < 1000; k++) {
        snprintf(from, sizeof from, "h%d", k);
        fresh += xnet_udp_reply_limit_allow(&crowd, from, 0);
    }
    CHECK(fresh == XNET_UDP_LAN_MAX_TRACKED);
    CHECK(xnet_udp_reply_limit_allow(&crowd, "late", 1000));   /* a second later the table has room again */

    printf("xnet_udp_lan_test: %s (%d failed)\n", failures ? "FAILED" : "all passed", failures);
    return failures ? 1 : 0;
}
