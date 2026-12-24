/* sodium_smoke_test.c: the statically built libsodium works on this platform: init, random bytes, X25519 key
 * agreement (crypto_kx), ChaCha20-Poly1305 (IETF) seal/open, and a changed byte refused. Exit 0 = passed.
 * [waw-decomp/bro1-native1] 2026-12-14 */
#include <sodium.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    unsigned char cpk[crypto_kx_PUBLICKEYBYTES], csk[crypto_kx_SECRETKEYBYTES];
    unsigned char spk[crypto_kx_PUBLICKEYBYTES], ssk[crypto_kx_SECRETKEYBYTES];
    unsigned char crx[crypto_kx_SESSIONKEYBYTES], ctx[crypto_kx_SESSIONKEYBYTES];
    unsigned char srx[crypto_kx_SESSIONKEYBYTES], stx[crypto_kx_SESSIONKEYBYTES];
    unsigned char nonce[crypto_aead_chacha20poly1305_ietf_NPUBBYTES];
    const unsigned char msg[] = "a datagram from the game";
    unsigned char sealed[sizeof msg + crypto_aead_chacha20poly1305_ietf_ABYTES], opened[sizeof msg];
    unsigned long long sealed_len = 0, opened_len = 0;
    int fails = 0;

    if (sodium_init() < 0) {
        puts("sodium_smoke_test: FAILED (sodium_init)");
        return 1;
    }
    crypto_kx_keypair(cpk, csk);
    crypto_kx_keypair(spk, ssk);
    fails += crypto_kx_client_session_keys(crx, ctx, cpk, csk, spk) != 0;
    fails += crypto_kx_server_session_keys(srx, stx, spk, ssk, cpk) != 0;
    fails += memcmp(ctx, srx, sizeof ctx) != 0 || memcmp(crx, stx, sizeof crx) != 0;
    randombytes_buf(nonce, sizeof nonce);
    crypto_aead_chacha20poly1305_ietf_encrypt(sealed, &sealed_len, msg, sizeof msg, NULL, 0, NULL, nonce, ctx);
    fails += crypto_aead_chacha20poly1305_ietf_decrypt(opened, &opened_len, NULL, sealed, sealed_len, NULL, 0,
                                                       nonce, srx) != 0 || memcmp(opened, msg, sizeof msg) != 0;
    sealed[3] ^= 1;
    fails += crypto_aead_chacha20poly1305_ietf_decrypt(opened, &opened_len, NULL, sealed, sealed_len, NULL, 0,
                                                       nonce, srx) == 0;
    printf("sodium_smoke_test: libsodium %s, %s\n", sodium_version_string(), fails ? "FAILED" : "all passed");
    return fails ? 1 : 0;
}
