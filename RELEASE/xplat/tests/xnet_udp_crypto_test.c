/* xnet_udp_crypto_test.c: keys and sealed packets for xnet_udp's groups (src/xnet_udp_crypto.c). Two installs in two
 * folders: key files made, reloaded the same, a damaged one replaced; matching sessions both ways; tampered header,
 * tampered body, wrong key id, unknown type, replays, out-of-order inside the window and too-old packets; fresh keys
 * per salt pair; size limits. Exit 0 = passed. [waw-decomp/bro1-native1] 2026-12-14 */
#include "../src/xnet_udp_crypto.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <direct.h>
#define make_dir(p) _mkdir(p)
#else
#include <sys/stat.h>
#define make_dir(p) mkdir(p, 0700)
#endif

static int failures;
#define CHECK(c) do { if (!(c)) { failures++; fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); } } while (0)

int main(int argc, char **argv)
{
    const char *base = argc > 1 ? argv[1] : ".";
    char dir_a[512], dir_b[512], keyfile[600];
    xnet_crypto_identity a, b, a2;
    xnet_crypto_session sa, sb, sa2;
    uint8_t salt_a[XNET_CRYPTO_SALT], salt_b[XNET_CRYPTO_SALT], salt_c[XNET_CRYPTO_SALT];
    uint8_t pkt[XNET_CRYPTO_MAX_PACKET], pkt1[XNET_CRYPTO_MAX_PACKET], body[XNET_CRYPTO_MAX_PACKET];
    size_t n, n1;
    int type = 0, i;
    FILE *f;

    snprintf(dir_a, sizeof dir_a, "%s/xnet_keys_a", base);
    snprintf(dir_b, sizeof dir_b, "%s/xnet_keys_b", base);
    make_dir(dir_a);
    make_dir(dir_b);
    snprintf(keyfile, sizeof keyfile, "%s/xnet_key.bin", dir_a);
    remove(keyfile);

    CHECK(xnet_crypto_identity_load(dir_a, &a) == 0);
    CHECK(xnet_crypto_identity_load(dir_b, &b) == 0);
    CHECK(memcmp(a.public_key, b.public_key, 32) != 0);
    CHECK(xnet_crypto_identity_load(dir_a, &a2) == 0 && !memcmp(&a, &a2, sizeof a));   /* kept across starts */
    f = fopen(keyfile, "r+b");                                                          /* damage it */
    if (f) {
        fseek(f, 40, SEEK_SET);
        fputc(0x55 ^ a.public_key[8], f);
        fclose(f);
    }
    CHECK(xnet_crypto_identity_load(dir_a, &a2) == 0 && memcmp(a.public_key, a2.public_key, 32) != 0);
    a = a2;

    xnet_crypto_salt(salt_a);
    xnet_crypto_salt(salt_b);
    CHECK(memcmp(salt_a, salt_b, sizeof salt_a) != 0);
    CHECK(xnet_crypto_session_start(&sa, &a, b.public_key, salt_a, salt_b) == 0);
    CHECK(xnet_crypto_session_start(&sb, &b, a.public_key, salt_b, salt_a) == 0);
    CHECK(!memcmp(sa.tx, sb.rx, 32) && !memcmp(sa.rx, sb.tx, 32) && memcmp(sa.tx, sa.rx, 32) != 0);
    CHECK(xnet_crypto_session_start(&sa2, &a, a.public_key, salt_a, salt_b) != 0);     /* not with myself */
    xnet_crypto_salt(salt_c);
    CHECK(xnet_crypto_session_start(&sa2, &a, b.public_key, salt_c, salt_b) == 0 && memcmp(sa2.tx, sa.tx, 32) != 0);

    /* a to b and back */
    n1 = xnet_crypto_seal(&sa, XNET_CRYPTO_DATA, "game datagram", 13, pkt1, sizeof pkt1);
    CHECK(n1 == XNET_CRYPTO_HEAD + 13 + XNET_CRYPTO_TAG);
    {
        uint8_t id[8];

        CHECK(xnet_crypto_peek_key_id(pkt1, n1, id) == 0 && !memcmp(id, a.public_key, 8));
    }
    CHECK(xnet_crypto_open(&sb, pkt1, n1, &type, body, sizeof body) == 13 && type == XNET_CRYPTO_DATA &&
          !memcmp(body, "game datagram", 13));
    CHECK(xnet_crypto_open(&sb, pkt1, n1, &type, body, sizeof body) == XNET_CRYPTO_REPLAY);
    n = xnet_crypto_seal(&sb, XNET_CRYPTO_KEEPALIVE, "", 0, pkt, sizeof pkt);
    CHECK(n == XNET_CRYPTO_HEAD + XNET_CRYPTO_TAG && xnet_crypto_open(&sa, pkt, n, &type, body, sizeof body) == 0 &&
          type == XNET_CRYPTO_KEEPALIVE);
    CHECK(xnet_crypto_open(&sa, pkt1, n1, &type, body, sizeof body) == XNET_CRYPTO_BAD_KEY);  /* own packet back */

    /* tampering */
    n = xnet_crypto_seal(&sa, XNET_CRYPTO_DATA, "abc", 3, pkt, sizeof pkt);
    pkt[XNET_CRYPTO_HEAD] ^= 1;
    CHECK(xnet_crypto_open(&sb, pkt, n, &type, body, sizeof body) == XNET_CRYPTO_BAD_TAG);
    pkt[XNET_CRYPTO_HEAD] ^= 1;
    pkt[4] = XNET_CRYPTO_PUNCH;     /* header is authenticated too */
    CHECK(xnet_crypto_open(&sb, pkt, n, &type, body, sizeof body) == XNET_CRYPTO_BAD_TAG);
    pkt[4] = 9;
    CHECK(xnet_crypto_open(&sb, pkt, n, &type, body, sizeof body) == XNET_CRYPTO_BAD_FRAME);
    pkt[4] = XNET_CRYPTO_DATA;
    pkt[3] = 2;
    CHECK(xnet_crypto_open(&sb, pkt, n, &type, body, sizeof body) == XNET_CRYPTO_BAD_FRAME);
    pkt[3] = XNET_CRYPTO_VERSION;
    CHECK(xnet_crypto_open(&sb, pkt, n, &type, body, sizeof body) == 3);   /* the failures didn't burn it */
    CHECK(xnet_crypto_open(&sb, pkt, n - 1, &type, body, sizeof body) < 0);

    /* out of order inside the window, too old outside it */
    {
        static uint8_t held[70][64];
        size_t held_n[70];

        for (i = 0; i < 70; i++)
            held_n[i] = xnet_crypto_seal(&sa, XNET_CRYPTO_DATA, &i, sizeof i, held[i], sizeof held[i]);
        CHECK(xnet_crypto_open(&sb, held[69], held_n[69], &type, body, sizeof body) == (int)sizeof i);
        CHECK(xnet_crypto_open(&sb, held[10], held_n[10], &type, body, sizeof body) == (int)sizeof i);
        CHECK(xnet_crypto_open(&sb, held[10], held_n[10], &type, body, sizeof body) == XNET_CRYPTO_REPLAY);
        CHECK(xnet_crypto_open(&sb, held[3], held_n[3], &type, body, sizeof body) == XNET_CRYPTO_REPLAY);
        CHECK(xnet_crypto_open(&sb, held[68], held_n[68], &type, body, sizeof body) == (int)sizeof i);
    }

    /* sizes */
    memset(body, 7, sizeof body);
    CHECK(xnet_crypto_seal(&sa, XNET_CRYPTO_DATA, body, XNET_CRYPTO_MAX_PAYLOAD, pkt, sizeof pkt) ==
          XNET_CRYPTO_MAX_PACKET);
    CHECK(xnet_crypto_seal(&sa, XNET_CRYPTO_DATA, body, XNET_CRYPTO_MAX_PAYLOAD + 1, pkt, sizeof pkt) == 0);
    CHECK(xnet_crypto_seal(&sa, 0, body, 1, pkt, sizeof pkt) == 0);
    CHECK(xnet_crypto_open(&sb, pkt, 10, &type, body, sizeof body) == XNET_CRYPTO_BAD_FRAME);

    /* Ed25519: kept across starts with the rest, signs, refuses a changed message or another key */
    {
        uint8_t sig[XNET_CRYPTO_SIG];
        static const uint8_t msg[] = "heartbeat body";

        CHECK(xnet_crypto_identity_load(dir_a, &a2) == 0 && !memcmp(a.sign_public, a2.sign_public, 32) &&
              !memcmp(a.sign_secret, a2.sign_secret, 64));
        CHECK(memcmp(a.sign_public, b.sign_public, 32) != 0);
        CHECK(xnet_crypto_sign(&a, msg, sizeof msg, sig) == 0);
        CHECK(xnet_crypto_verify(sig, msg, sizeof msg, a.sign_public) == 1);
        CHECK(xnet_crypto_verify(sig, msg, sizeof msg - 1, a.sign_public) == 0);
        CHECK(xnet_crypto_verify(sig, msg, sizeof msg, b.sign_public) == 0);
        sig[5] ^= 0x10;
        CHECK(xnet_crypto_verify(sig, msg, sizeof msg, a.sign_public) == 0);
    }

    /* HELLO */
    {
        xnet_hello h, back;

        memset(&h, 0, sizeof h);
        memcpy(h.public_key, a.public_key, 32);
        memcpy(h.salt, salt_a, 16);
        strcpy(h.build, "bro-1.0 usa");
        h.reply = 1;
        n = xnet_hello_encode(&h, pkt, sizeof pkt);
        CHECK(n == XNET_HELLO_SIZE && xnet_hello_decode(pkt, n, &back) == 1 && !memcmp(&h, &back, sizeof h));
        CHECK(xnet_hello_decode(pkt, n - 1, &back) == 0 && xnet_hello_decode(pkt, n + 1, &back) == 0);
        pkt[5] = 2;
        CHECK(xnet_hello_decode(pkt, n, &back) == 0);
        pkt[5] = 1;
        pkt[54 + 20] = 'x';     /* a byte after the build's terminator */
        CHECK(xnet_hello_decode(pkt, n, &back) == 0);
        pkt[54 + 20] = 0;
        pkt[54 + 3] = 0x07;     /* a control character */
        CHECK(xnet_hello_decode(pkt, n, &back) == 0);
        pkt[54 + 3] = (char)0xC3;   /* a cut UTF-8 sequence */
        pkt[54 + 4] = 0;
        CHECK(xnet_hello_decode(pkt, n, &back) == 0);
        memset(h.build, 'b', XNET_HELLO_BUILD);   /* exactly full: no terminator in the field, still good */
        h.build[XNET_HELLO_BUILD] = 0;
        n = xnet_hello_encode(&h, pkt, sizeof pkt);
        CHECK(n == XNET_HELLO_SIZE && xnet_hello_decode(pkt, n, &back) == 1 && strlen(back.build) == 32);
    }

    remove(keyfile);
    snprintf(keyfile, sizeof keyfile, "%s/xnet_key.bin", dir_b);
    remove(keyfile);
    printf("xnet_udp_crypto_test: %s (%d failed)\n", failures ? "FAILED" : "all passed", failures);
    return failures ? 1 : 0;
}
