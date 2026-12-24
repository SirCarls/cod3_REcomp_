/* xplat/sha1.h: the SHA-1 checksum of a block of bytes, written after FIPS 180-4 ("Secure Hash Standard", section 6.1).
 * It tells one file from another; it isn't meant for keeping secrets. [portable-1221] 2026-12-22
 *
 *     char checksum[XPLAT_SHA1_TEXT];
 *     xplat_sha1(bytes, size, checksum);      // "681724c40e250e584e6585dd903e05afa00a8634"
 *
 * Header only, C and C++. */
#ifndef XPLAT_SHA1_H
#define XPLAT_SHA1_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#define XPLAT_SHA1_TEXT 41      /* 40 hexadecimal digits and the end of the string */

static inline uint32_t xplat_sha1_rotate_left(uint32_t value, unsigned bits)
{
    return (value << bits) | (value >> (32u - bits));
}

/* One block of 64 bytes into the five words of the checksum. */
static inline void xplat_sha1_block(uint32_t state[5], const uint8_t block[64])
{
    uint32_t schedule[80];
    uint32_t a = state[0], b = state[1], c = state[2], d = state[3], e = state[4];
    unsigned round;

    for (round = 0; round < 16; round++, block += 4)
        schedule[round] = (uint32_t)block[0] << 24 | (uint32_t)block[1] << 16 | (uint32_t)block[2] << 8 | block[3];
    for (; round < 80; round++)
        schedule[round] = xplat_sha1_rotate_left(schedule[round - 3] ^ schedule[round - 8] ^ schedule[round - 14]
                                                 ^ schedule[round - 16], 1);

    for (round = 0; round < 80; round++) {
        uint32_t mixed, constant, next;

        if (round < 20) {
            mixed = (b & c) | (~b & d);
            constant = 0x5A827999u;
        } else if (round < 40) {
            mixed = b ^ c ^ d;
            constant = 0x6ED9EBA1u;
        } else if (round < 60) {
            mixed = (b & c) | (b & d) | (c & d);
            constant = 0x8F1BBCDCu;
        } else {
            mixed = b ^ c ^ d;
            constant = 0xCA62C1D6u;
        }
        next = xplat_sha1_rotate_left(a, 5) + mixed + e + constant + schedule[round];
        e = d;
        d = c;
        c = xplat_sha1_rotate_left(b, 30);
        b = a;
        a = next;
    }
    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
}

/* The checksum of `size` bytes as lower-case hexadecimal digits. */
static inline void xplat_sha1(const void *bytes, size_t size, char text[XPLAT_SHA1_TEXT])
{
    static const char digits[] = "0123456789abcdef";
    uint32_t state[5] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u};
    const uint8_t *data = (const uint8_t *)bytes;
    const uint64_t bits = (uint64_t)size * 8u;
    const size_t rest = size % 64u;
    uint8_t end[128];
    size_t done, end_size;
    unsigned i;

    for (done = 0; done + 64u <= size; done += 64u)
        xplat_sha1_block(state, data + done);

    /* The last bytes, a one bit, zeros, and the length in bits in the last eight bytes. */
    memset(end, 0, sizeof end);
    if (rest)
        memcpy(end, data + done, rest);
    end[rest] = 0x80;
    end_size = rest < 56u ? 64u : 128u;
    for (i = 0; i < 8; i++)
        end[end_size - 1u - i] = (uint8_t)(bits >> (8u * i));
    xplat_sha1_block(state, end);
    if (end_size == 128u)
        xplat_sha1_block(state, end + 64);

    for (i = 0; i < 40; i++)
        text[i] = digits[(state[i / 8] >> (28u - 4u * (i % 8))) & 15u];
    text[40] = '\0';
}

#ifdef __cplusplus
}
#endif

#endif
