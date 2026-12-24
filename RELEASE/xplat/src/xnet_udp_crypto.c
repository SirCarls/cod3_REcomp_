/* xnet_udp_crypto.c: see xnet_udp_crypto.h. [waw-decomp/bro1-native1] 2026-12-14. Project code, MIT; libsodium
 * (ISC) is linked, not copied. */
#include "xnet_udp_crypto.h"
#include "xplat/xnet_udp.h"

#include <sodium.h>
#include <stdio.h>
#include <string.h>

#if defined(_WIN32)
#include <io.h>
#define KEY_SEP "\\"
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#define KEY_SEP "/"
#endif

static const uint8_t frame_magic[3] = {'X', 'N', 'G'};

static int ready(void)
{
    return sodium_init() >= 0;     /* safe to call again; 1 = already done */
}

/* ---- identity ---- */
static int save_key(const char *path, const xnet_crypto_identity *id)
{
    FILE *f;
#if defined(_WIN32)
    f = fopen(path, "wb");     /* the userdata folder is the player's own */
#else
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);   /* owner-only from the start, no window */

    f = fd >= 0 ? fdopen(fd, "wb") : NULL;
    if (!f && fd >= 0)
        close(fd);
#endif
    if (!f)
        return -1;
    if (fwrite(id->secret_key, 1, XNET_CRYPTO_KEY, f) != XNET_CRYPTO_KEY ||
        fwrite(id->public_key, 1, XNET_CRYPTO_KEY, f) != XNET_CRYPTO_KEY ||
        fwrite(id->sign_secret, 1, crypto_sign_SEEDBYTES, f) != crypto_sign_SEEDBYTES) {
        fclose(f);
        return -1;
    }
    return fclose(f) == 0 ? 0 : -1;
}

int xnet_crypto_identity_load(const char *key_dir, xnet_crypto_identity *out)
{
    char path[1024];
    uint8_t check[XNET_CRYPTO_KEY], seed[crypto_sign_SEEDBYTES];
    FILE *f;
    int good = 0;

    if (!ready() || !key_dir || !*key_dir)
        return -1;
    if (snprintf(path, sizeof path, "%s" KEY_SEP "xnet_key.bin", key_dir) >= (int)sizeof path)
        return -1;
    f = fopen(path, "rb");
    if (f) {
        good = fread(out->secret_key, 1, XNET_CRYPTO_KEY, f) == XNET_CRYPTO_KEY &&
               fread(out->public_key, 1, XNET_CRYPTO_KEY, f) == XNET_CRYPTO_KEY &&
               fread(seed, 1, sizeof seed, f) == sizeof seed && fgetc(f) == EOF;
        fclose(f);
        good = good && crypto_sign_seed_keypair(out->sign_public, out->sign_secret, seed) == 0;
        sodium_memzero(seed, sizeof seed);
        /* the public half must be the secret half's: a damaged file is replaced, never used */
        good = good && crypto_scalarmult_base(check, out->secret_key) == 0 &&
               sodium_memcmp(check, out->public_key, XNET_CRYPTO_KEY) == 0;
        sodium_memzero(check, sizeof check);
    }
    if (good)
        return 0;
    if (f)
        fprintf(stderr, "[xnet] %s is damaged: a new key pair is made\n", path);
    crypto_kx_keypair(out->public_key, out->secret_key);
    randombytes_buf(seed, sizeof seed);
    crypto_sign_seed_keypair(out->sign_public, out->sign_secret, seed);   /* sign_secret begins with the seed */
    sodium_memzero(seed, sizeof seed);
    if (save_key(path, out) != 0) {
        fprintf(stderr, "[xnet] can't save %s: this key pair lasts until the game closes\n", path);
        return 0;      /* still usable for this run */
    }
    return 0;
}

void xnet_crypto_salt(uint8_t salt[XNET_CRYPTO_SALT])
{
    if (ready())
        randombytes_buf(salt, XNET_CRYPTO_SALT);
}

/* ---- sessions ---- */
int xnet_crypto_session_start(xnet_crypto_session *s, const xnet_crypto_identity *me,
                              const uint8_t peer_public[XNET_CRYPTO_KEY], const uint8_t my_salt[XNET_CRYPTO_SALT],
                              const uint8_t peer_salt[XNET_CRYPTO_SALT])
{
    uint8_t rx[crypto_kx_SESSIONKEYBYTES], tx[crypto_kx_SESSIONKEYBYTES];
    const uint8_t *client_salt, *server_salt;
    crypto_generichash_state h;
    int cmp, bad;

    if (!ready())
        return -1;
    memset(s, 0, sizeof *s);
    cmp = memcmp(me->public_key, peer_public, XNET_CRYPTO_KEY);
    if (cmp == 0)
        return -1;
    /* the lower public key plays crypto_kx's "client": both sides agree without another message */
    if (cmp < 0)
        bad = crypto_kx_client_session_keys(rx, tx, me->public_key, me->secret_key, peer_public);
    else
        bad = crypto_kx_server_session_keys(rx, tx, me->public_key, me->secret_key, peer_public);
    if (bad)
        return -1;     /* a low-order peer key */
    client_salt = cmp < 0 ? my_salt : peer_salt;
    server_salt = cmp < 0 ? peer_salt : my_salt;
    /* each direction's key: BLAKE2b(kx key, client salt, server salt): fresh per hello pair */
    crypto_generichash_init(&h, NULL, 0, XNET_CRYPTO_KEY);
    crypto_generichash_update(&h, tx, sizeof tx);
    crypto_generichash_update(&h, client_salt, XNET_CRYPTO_SALT);
    crypto_generichash_update(&h, server_salt, XNET_CRYPTO_SALT);
    crypto_generichash_final(&h, s->tx, XNET_CRYPTO_KEY);
    crypto_generichash_init(&h, NULL, 0, XNET_CRYPTO_KEY);
    crypto_generichash_update(&h, rx, sizeof rx);
    crypto_generichash_update(&h, client_salt, XNET_CRYPTO_SALT);
    crypto_generichash_update(&h, server_salt, XNET_CRYPTO_SALT);
    crypto_generichash_final(&h, s->rx, XNET_CRYPTO_KEY);
    sodium_memzero(rx, sizeof rx);
    sodium_memzero(tx, sizeof tx);
    memcpy(s->my_id, me->public_key, 8);
    memcpy(s->peer_id, peer_public, 8);
    s->tx_counter = 1;
    return 0;
}

/* ---- frames ---- */
static void put_u64(uint8_t *p, uint64_t v)
{
    int i;

    for (i = 0; i < 8; i++)
        p[i] = (uint8_t)(v >> (8 * i));
}

static uint64_t get_u64(const uint8_t *p)
{
    uint64_t v = 0;
    int i;

    for (i = 7; i >= 0; i--)
        v = v << 8 | p[i];
    return v;
}

/* the IETF nonce: 4 zero bytes and the 64-bit counter (each direction has its own key, so counters never meet) */
static void make_nonce(uint8_t nonce[crypto_aead_chacha20poly1305_IETF_NPUBBYTES], uint64_t counter)
{
    memset(nonce, 0, crypto_aead_chacha20poly1305_IETF_NPUBBYTES);
    put_u64(nonce + 4, counter);
}

size_t xnet_crypto_seal(xnet_crypto_session *s, int type, const void *payload, size_t size, uint8_t *out,
                        size_t out_size)
{
    uint8_t nonce[crypto_aead_chacha20poly1305_IETF_NPUBBYTES];
    unsigned long long sealed = 0;

    if (size > XNET_CRYPTO_MAX_PAYLOAD || out_size < XNET_CRYPTO_HEAD + size + XNET_CRYPTO_TAG ||
        s->tx_counter == UINT64_MAX || type < XNET_CRYPTO_HELLO || type > XNET_CRYPTO_BYE)
        return 0;
    memcpy(out, frame_magic, 3);
    out[3] = XNET_CRYPTO_VERSION;
    out[4] = (uint8_t)type;
    memcpy(out + 5, s->my_id, 8);
    put_u64(out + 13, s->tx_counter);
    out[21] = 0;
    make_nonce(nonce, s->tx_counter);
    crypto_aead_chacha20poly1305_ietf_encrypt(out + XNET_CRYPTO_HEAD, &sealed, (const uint8_t *)payload, size, out,
                                              XNET_CRYPTO_HEAD, NULL, nonce, s->tx);
    s->tx_counter++;
    return XNET_CRYPTO_HEAD + (size_t)sealed;
}

int xnet_crypto_peek_key_id(const uint8_t *packet, size_t size, uint8_t id_out[8])
{
    if (size < XNET_CRYPTO_HEAD + XNET_CRYPTO_TAG || size > XNET_CRYPTO_MAX_PACKET ||
        memcmp(packet, frame_magic, 3) != 0 || packet[3] != XNET_CRYPTO_VERSION)
        return -1;
    memcpy(id_out, packet + 5, 8);
    return 0;
}

int xnet_crypto_open(xnet_crypto_session *s, const uint8_t *packet, size_t size, int *type_out, uint8_t *payload_out,
                     size_t payload_size)
{
    uint8_t nonce[crypto_aead_chacha20poly1305_IETF_NPUBBYTES], id[8];
    unsigned long long opened = 0;
    uint64_t counter, behind;
    size_t body;

    if (xnet_crypto_peek_key_id(packet, size, id) != 0 || packet[4] < XNET_CRYPTO_HELLO ||
        packet[4] > XNET_CRYPTO_BYE || packet[21] != 0)
        return XNET_CRYPTO_BAD_FRAME;    /* unknown types are dropped (rule 11) */
    if (memcmp(id, s->peer_id, 8) != 0)
        return XNET_CRYPTO_BAD_KEY;
    body = size - XNET_CRYPTO_HEAD - XNET_CRYPTO_TAG;
    if (body > payload_size)
        return XNET_CRYPTO_BAD_FRAME;
    counter = get_u64(packet + 13);
    if (counter == 0)
        return XNET_CRYPTO_BAD_FRAME;
    /* replay check before the work of opening, and the window only moves after the tag is good */
    if (counter <= s->rx_highest) {
        behind = s->rx_highest - counter;
        if (behind >= 64 || (s->rx_window >> behind & 1u))
            return XNET_CRYPTO_REPLAY;
    }
    make_nonce(nonce, counter);
    if (crypto_aead_chacha20poly1305_ietf_decrypt(payload_out, &opened, NULL, packet + XNET_CRYPTO_HEAD,
                                                  size - XNET_CRYPTO_HEAD, packet, XNET_CRYPTO_HEAD, nonce,
                                                  s->rx) != 0)
        return XNET_CRYPTO_BAD_TAG;
    if (counter > s->rx_highest) {
        uint64_t ahead = counter - s->rx_highest;

        s->rx_window = ahead >= 64 ? 1u : (s->rx_window << ahead | 1u);
        s->rx_highest = counter;
    } else {
        s->rx_window |= (uint64_t)1 << (s->rx_highest - counter);
    }
    if (type_out)
        *type_out = packet[4];
    return (int)opened;
}

/* ---- signing ---- */
int xnet_crypto_sign(const xnet_crypto_identity *me, const uint8_t *msg, size_t size, uint8_t sig[XNET_CRYPTO_SIG])
{
    if (!ready())
        return -1;
    return crypto_sign_detached(sig, NULL, msg, size, me->sign_secret) == 0 ? 0 : -1;
}

int xnet_crypto_verify(const uint8_t sig[XNET_CRYPTO_SIG], const uint8_t *msg, size_t size,
                       const uint8_t sign_public[XNET_CRYPTO_KEY])
{
    if (!ready())
        return 0;
    return crypto_sign_verify_detached(sig, msg, size, sign_public) == 0;
}

/* ---- HELLO ---- */
size_t xnet_hello_encode(const xnet_hello *in, uint8_t *out, size_t size)
{
    size_t len = strnlen(in->build, XNET_HELLO_BUILD + 1);

    if (size < XNET_HELLO_SIZE || len > XNET_HELLO_BUILD)
        return 0;
    memcpy(out, frame_magic, 3);
    out[3] = XNET_CRYPTO_VERSION;
    out[4] = XNET_CRYPTO_HELLO;
    out[5] = in->reply ? 1 : 0;
    memcpy(out + 6, in->public_key, 32);
    memcpy(out + 38, in->salt, 16);
    memset(out + 54, 0, XNET_HELLO_BUILD);
    memcpy(out + 54, in->build, len);
    return XNET_HELLO_SIZE;
}

int xnet_hello_decode(const uint8_t *data, size_t size, xnet_hello *out)
{
    char clean[XNET_HELLO_BUILD + 1];
    size_t len, i;

    memset(out, 0, sizeof *out);
    if (!data || size != XNET_HELLO_SIZE || memcmp(data, frame_magic, 3) != 0 || data[3] != XNET_CRYPTO_VERSION ||
        data[4] != XNET_CRYPTO_HELLO || data[5] > 1)
        return 0;
    len = strnlen((const char *)data + 54, XNET_HELLO_BUILD);
    for (i = len; i < XNET_HELLO_BUILD; i++)
        if (data[54 + i] != 0)
            return 0;       /* bytes after the terminator: refused */
    if (xnet_udp_clean_text((const char *)data + 54, len, clean, sizeof clean, XNET_HELLO_BUILD) != len ||
        memcmp(clean, data + 54, len) != 0)
        return 0;           /* not clean as sent: refused, not cleaned */
    out->reply = data[5];
    memcpy(out->public_key, data + 6, 32);
    memcpy(out->salt, data + 38, 16);
    memcpy(out->build, data + 54, len);
    out->build[len] = '\0';
    return 1;
}
