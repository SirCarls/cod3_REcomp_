/* bro_native_data.c: see bro_native_data.h. [bro1-native1] 2026-12-15
 *
 * BRO_NATIVE_DATA_CHECK=<native_data.tsv> (test runs): proves that nothing uses the listed addresses in the emulated
 * memory any more. Each gets 0xA5 bytes at the start, so a use left over reads nonsense and shows; and every ten
 * seconds an address whose bytes changed goes to the log, once, as a write left over. */
#include "bro_native_data.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"

/* On a 64-byte line, as the section is in the emulated memory: an 8-byte value never straddles two lines. */
_Alignas(64) uint8_t bro_native_data[BRO_DATA_BYTES];

#define JUNK 0xA5
#define MAX_CHECKED 16384

static struct { uint32_t address, bytes; } checked[MAX_CHECKED];
static unsigned checked_count;

static void check_start(const char *path)
{
    FILE *list = fopen(path, "r");
    char line[256];

    if (!list) {
        fprintf(stderr, "[data] BRO_NATIVE_DATA_CHECK: can't read %s\n", path);
        return;
    }
    while (checked_count < MAX_CHECKED && fgets(line, sizeof line, list)) {
        unsigned address, bytes;

        if (line[0] == '#' || sscanf(line, "%x %u", &address, &bytes) != 2 || address < BRO_DATA_FIRST ||
            bytes > 8 || address + bytes > BRO_DATA_FIRST + BRO_DATA_BYTES)
            continue;
        checked[checked_count].address = address;
        checked[checked_count++].bytes = bytes;
        memset((void *)XBOX_PTR(address), JUNK, bytes);
    }
    fclose(list);
    fprintf(stderr, "[data] checking %u native variables: junk in their old places\n", checked_count);
}

void bro_native_data_start(void)
{
    const char *list = getenv("BRO_NATIVE_DATA_CHECK");

    memcpy(bro_native_data, (const void *)XBOX_PTR(BRO_DATA_FIRST), sizeof bro_native_data);
    if (list && *list)
        check_start(list);
}

void bro_native_data_check(double seconds)
{
    static double next = 10.0;
    unsigned i, b, changed = 0;

    if (!checked_count || seconds < next)
        return;
    next = seconds + 10.0;
    for (i = 0; i < checked_count; i++) {
        const uint8_t *old = (const uint8_t *)XBOX_PTR(checked[i].address);

        for (b = 0; b < checked[i].bytes && old[b] == JUNK; b++)
            ;
        if (b == checked[i].bytes)
            continue;
        fprintf(stderr, "[data] 0x%08X is still written in the emulated memory\n", checked[i].address);
        memset((void *)XBOX_PTR(checked[i].address), JUNK, checked[i].bytes);
        changed++;
    }
    fprintf(stderr, "[data] %.0f s: %u of %u old places written\n", seconds, changed, checked_count);
}
