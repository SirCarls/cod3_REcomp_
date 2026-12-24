/* [waw-decomp/bro1-native1] 2026-12-15 The multiplayer program only: the message readers that could read past the end
 * of a packet, natively, with the packet's size checked before the bytes are touched (proof/MP-SECURITY.md rows 1, 2).
 * A good packet reads exactly as in the game's own code; addresses are codmp_xboxf.xbe's.
 *
 *   MSG_ReadLong        0x0021BC40  message in eax; -1 when the 4 bytes aren't all there (the game read them first)
 *   MSG_ReadString      0x0021BB80  message in edi; the text in the game's static buffer 0x004FDE70
 *   MSG_ReadStringLine  0x0021BB10  message in edi; the same code with the buffer 0x004FDD70
 *
 * The game looks for the text's end with no limit, so a packet without one made it read on through whatever follows.
 * Here the search stops at the packet's end or at 255 characters, which the game refuses anyway (empty text, nothing
 * consumed). Message: +0x04 data, +0x0C size, +0x10 bytes read so far. */
#include <stdint.h>

#include "recomp_types.h"
#include "bro_mp_messages.h"

#define MSG_DATA        0x04u
#define MSG_SIZE        0x0Cu
#define MSG_READ        0x10u
#define STRING_BUFFER   0x004FDE70u
#define LINE_BUFFER     0x004FDD70u
#define STRING_BYTES    0x100

static void read_string(uint32_t message, uint32_t buffer)
{
    uint32_t data = MEM32(message + MSG_DATA);
    int32_t size = (int32_t)MEM32(message + MSG_SIZE), at = (int32_t)MEM32(message + MSG_READ);
    int32_t limit = 0, length = 0;

    if (at >= 0 && at < size)
        limit = size - at < STRING_BYTES ? size - at : STRING_BYTES;
    while (length < limit && MEM8(data + (uint32_t)(at + length)))
        length++;
    if (length == limit) {              /* no end inside the packet, or too long: refused, as the game does */
        MEM8(buffer) = 0;
    } else {
        for (int32_t i = 0; i <= length; i++)
            MEM8(buffer + (uint32_t)i) = MEM8(data + (uint32_t)(at + i));
        MEM32(message + MSG_READ) = (uint32_t)(at + length + 1);
    }
    g_eax = buffer;
    g_esp += 4u;    /* ret */
}

void bro_mp_read_string(void)
{
    read_string(g_edi, STRING_BUFFER);
}

void bro_mp_read_string_line(void)
{
    read_string(g_edi, LINE_BUFFER);
}

void bro_mp_read_long(void)
{
    uint32_t message = g_eax, at = MEM32(message + MSG_READ);
    int32_t size = (int32_t)MEM32(message + MSG_SIZE), after = (int32_t)(at + 4u);

    g_eax = (int32_t)at >= 0 && after <= size ? MEM32(MEM32(message + MSG_DATA) + at) : 0xFFFFFFFFu;
    MEM32(message + MSG_READ) = (uint32_t)after;
    g_esp += 4u;    /* ret */
}
