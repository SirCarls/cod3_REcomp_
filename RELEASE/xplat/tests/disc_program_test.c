/* disc_program_test.c: xplat/sha1.h and xplat/disc_program.h. [portable-1221] 2026-12-22
 *
 * The checksums are FIPS 180-4's examples and sizes around the end of a block (Python's hashlib gave those). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <xplat/disc_program.h>

static int failures;

static void check(int right, const char *what)
{
    if (!right) {
        printf("WRONG: %s\n", what);
        failures++;
    }
}

static void check_sha1(const void *bytes, size_t size, const char *expected)
{
    char text[XPLAT_SHA1_TEXT];

    xplat_sha1(bytes, size, text);
    if (strcmp(text, expected) != 0) {
        printf("WRONG: SHA-1 of %zu bytes is %s, not %s\n", size, text, expected);
        failures++;
    }
}

static void test_sha1(void)
{
    /* so many letters 'a' */
    static const struct { size_t size; const char *sha1; } rows[] = {
        {1, "86f7e437faa5a7fce15d1ddcb9eaeaea377667b8"},
        {55, "c1c8bbdc22796e28c0e15163d20899b65621d65a"},
        {56, "c2db330f6083854c99d4b5bfb6e8f29f201be699"},
        {63, "03f09f5b158a7a8cdad920bddc29b81c18a551f5"},
        {64, "0098ba824b5c16427bd7a1122a5a442a25ec644d"},
        {65, "11655326c708d70319be2610e8a57d9a5b959d3b"},
        {119, "ee971065aaa017e0632a8ca6c77bb3bf8b1dfc56"},
        {120, "f34c1488385346a55709ba056ddd08280dd4c6d6"},
        {128, "ad5b3fdbcb526778c2839d2f151ea753995e26a0"},
        {1000000, "34aa973cd4c4daa4f61eeb2bdbad27316534016f"},
    };
    char *letters = (char *)malloc(1000000);
    size_t i;

    check_sha1("", 0, "da39a3ee5e6b4b0d3255bfef95601890afd80709");
    check_sha1("abc", 3, "a9993e364706816aba3e25717850c26c9cd0d89d");
    check_sha1("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq", 56, "84983e441c3bd26ebaae4aa1f95129e5e54670f1");
    if (!letters) {
        check(0, "no memory for a million letters");
        return;
    }
    memset(letters, 'a', 1000000);
    for (i = 0; i < sizeof rows / sizeof rows[0]; i++)
        check_sha1(letters, rows[i].size, rows[i].sha1);
    free(letters);
}

static void test_disc_program(void)
{
    static const xplat_disc_edition editions[] = {
        {"1111111111111111111111111111111111111111", "Game (World)", 1},
        {"2222222222222222222222222222222222222222", "Game (Germany)", 1},
        {"3333333333333333333333333333333333333333", "Game (Japan)", 0},
    };
    const xplat_disc_program program = {"default.xex", editions, 3}, not_written_down = {NULL, NULL, 0};
    const char *changed = "4444444444444444444444444444444444444444";
    char text[2048];

    check(xplat_disc_program_fits(&program, editions[0].sha1), "the disc it was made from fits");
    check(xplat_disc_program_fits(&program, editions[1].sha1), "an edition with the same code fits");
    check(!xplat_disc_program_fits(&program, editions[2].sha1), "an edition with other code doesn't fit");
    check(!xplat_disc_program_fits(&program, changed), "a changed file doesn't fit");
    check(xplat_disc_program_fits(&not_written_down, changed), "without a record nothing is refused");

    xplat_disc_program_message(text, sizeof text, "Game", "/games/default.xex", &program, editions[2].sha1);
    check(strstr(text, "Built from: Game (World)\n") != NULL, "the message names the disc it was made from");
    check(strstr(text, "In the game folder: Game (Japan)\n") != NULL, "the message names the disc in the folder");
    check(strstr(text, "File: /games/default.xex") != NULL, "the message names the file");
    xplat_disc_program_message(text, sizeof text, "Game", "/games/default.xex", &program, changed);
    check(strstr(text, "In the game folder: no disc this build knows") != NULL, "the message says the file is unknown");
}

int main(void)
{
    test_sha1();
    test_disc_program();
    printf("disc_program_test: %d wrong\n", failures);
    return failures != 0;
}
