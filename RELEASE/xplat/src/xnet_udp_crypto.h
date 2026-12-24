/* xnet_udp_crypto.h: keys and sealed packets for xnet_udp's groups (internal to xplat; the games never call it).
 *
 * The design is MP-SAFETY-INFRA.md 4.7 (dev/agents/memory-360/), with libsodium (ISC, owner's OK 2026-12-14):
 *   - each install makes one X25519 key pair (key agreement) and one Ed25519 key pair (signing: list-server heartbeats,
 *     CoD3 lane's CODM) on first start, kept in its userdata (key_dir/xnet_key.bin, 96 bytes: X25519 secret, X25519
 *     public, Ed25519 seed; owner-only permissions); only the public halves ever leave the PC;
 *   - two members agree session keys with crypto_kx from their key pairs plus a random 16-byte salt each side sends
 *     in its hello, so every session (every hello pair) has fresh keys even between the same two installs;
 *   - every packet is framed (4.7, SECURITY.md rule 11): magic "XNG", version, type, the sender's key id (the first
 *     8 bytes of its public key), a 64-bit counter, then the payload sealed with ChaCha20-Poly1305-IETF; the header
 *     is the additional data, so it can't be changed either. At most XNET_CRYPTO_MAX_PACKET (1,400) bytes, so nothing
 *     is split;
 *   - a packet that fails its tag, comes from another key id, or repeats or is older than the 64-packet window is
 *     refused and counted by the caller.
 * Noise IK/XX (4.7) is the later form of the handshake; this static-key + salt agreement is what phase 1 needs
 * (keys are known from the invite or the meeting server) and is replaced without changing the frame.
 * [waw-decomp/bro1-native1] 2026-12-14. Project code, MIT. */
#ifndef XNET_UDP_CRYPTO_H
#define XNET_UDP_CRYPTO_H

#include <stddef.h>
#include <stdint.h>

#define XNET_CRYPTO_KEY        32u
#define XNET_CRYPTO_SALT       16u
#define XNET_CRYPTO_HEAD       22u     /* magic 3 + version 1 + type 1 + key id 8 + counter 8 + reserved 1 */
#define XNET_CRYPTO_TAG        16u
#define XNET_CRYPTO_MAX_PACKET 1400u
#define XNET_CRYPTO_MAX_PAYLOAD (XNET_CRYPTO_MAX_PACKET - XNET_CRYPTO_HEAD - XNET_CRYPTO_TAG)
#define XNET_CRYPTO_VERSION    1u

enum { XNET_CRYPTO_HELLO = 1, XNET_CRYPTO_DATA = 2, XNET_CRYPTO_KEEPALIVE = 3, XNET_CRYPTO_PUNCH = 4,
       XNET_CRYPTO_BYE = 5 };

/* refusals (open returns one of these, negative) */
enum { XNET_CRYPTO_BAD_FRAME = -1, XNET_CRYPTO_BAD_KEY = -2, XNET_CRYPTO_BAD_TAG = -3, XNET_CRYPTO_REPLAY = -4 };

typedef struct xnet_crypto_identity {
    uint8_t public_key[XNET_CRYPTO_KEY];     /* X25519, for crypto_kx */
    uint8_t secret_key[XNET_CRYPTO_KEY];
    uint8_t sign_public[XNET_CRYPTO_KEY];    /* Ed25519 */
    uint8_t sign_secret[64];                 /* libsodium's form: seed + public */
} xnet_crypto_identity;

#define XNET_CRYPTO_SIG 64u
/* Ed25519 over msg; 0 on success. */
int xnet_crypto_sign(const xnet_crypto_identity *me, const uint8_t *msg, size_t size, uint8_t sig[XNET_CRYPTO_SIG]);
/* 1 = the signature is good for that public key, 0 = refused. */
int xnet_crypto_verify(const uint8_t sig[XNET_CRYPTO_SIG], const uint8_t *msg, size_t size,
                       const uint8_t sign_public[XNET_CRYPTO_KEY]);

/* HELLO: the XNG frame's HELLO type, plain (it carries nothing secret), fixed size:
 * "XNG" | version 1 | type HELLO | reply u8 (0/1) | X25519 public[32] | salt[16] | build[32] (text, NUL-padded).
 * The session keys come from both HELLOs. Decoding refuses anything but exactly this (size, magic, version, type,
 * reply 0/1, build clean UTF-8 then only NULs). */
#define XNET_HELLO_BUILD 32u
#define XNET_HELLO_SIZE  (6u + 32u + 16u + XNET_HELLO_BUILD)
typedef struct xnet_hello {
    uint8_t public_key[XNET_CRYPTO_KEY];
    uint8_t salt[XNET_CRYPTO_SALT];
    char build[XNET_HELLO_BUILD + 1];
    uint8_t reply;      /* 1 = an answer to a HELLO (don't answer it again) */
} xnet_hello;
size_t xnet_hello_encode(const xnet_hello *in, uint8_t *out, size_t size);
int    xnet_hello_decode(const uint8_t *data, size_t size, xnet_hello *out);   /* 1 = good, 0 = refused */

typedef struct xnet_crypto_session {
    uint8_t tx[XNET_CRYPTO_KEY], rx[XNET_CRYPTO_KEY];
    uint8_t my_id[8], peer_id[8];
    uint64_t tx_counter;    /* next counter to send; starts at 1 */
    uint64_t rx_highest;    /* highest counter accepted; 0 = none yet */
    uint64_t rx_window;     /* bit n set: counter rx_highest - n was accepted */
} xnet_crypto_session;

/* 0 on success. Loads key_dir/xnet_key.bin, or makes and saves a new pair if there is none (or it is damaged). */
int xnet_crypto_identity_load(const char *key_dir, xnet_crypto_identity *out);
/* A fresh random salt for a hello. */
void xnet_crypto_salt(uint8_t salt[XNET_CRYPTO_SALT]);
/* Session keys for me and a peer, from both hellos' salts. Both sides get matching tx/rx. 0 on success, -1 if the
 * peer's public key is unusable (or is my own). */
int xnet_crypto_session_start(xnet_crypto_session *s, const xnet_crypto_identity *me,
                              const uint8_t peer_public[XNET_CRYPTO_KEY], const uint8_t my_salt[XNET_CRYPTO_SALT],
                              const uint8_t peer_salt[XNET_CRYPTO_SALT]);
/* Frames and seals: returns the packet size, or 0 if the payload is too big or the counter is spent. */
size_t xnet_crypto_seal(xnet_crypto_session *s, int type, const void *payload, size_t size, uint8_t *out,
                        size_t out_size);
/* Checks and opens: returns the payload size (>= 0) and the type, or an XNET_CRYPTO_* refusal. */
int xnet_crypto_open(xnet_crypto_session *s, const uint8_t *packet, size_t size, int *type_out, uint8_t *payload_out,
                     size_t payload_size);
/* The key id a packet claims (to find its session); 0 on success, -1 if it isn't one of ours. */
int xnet_crypto_peek_key_id(const uint8_t *packet, size_t size, uint8_t id_out[8]);

#endif
