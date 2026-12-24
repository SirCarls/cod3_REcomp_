/* [waw-decomp/bro1-native1] 2026-12-15 The multiplayer program only: which frame a game variable changes in.
 *   BRO_MP_WATCH=ADDR[,ADDR...]   each guest address's 32-bit word (codmp_xboxf.xbe's addresses, hexadecimal with 0x)
 *                                 is compared at every frame's end; a change is logged with both values, as a number
 *                                 and as a float, and with the last indirect calls (which function set it off)
 *   BRO_NET_LOG=1                 Demonware's own messages (its log function 0x000D52B0, which the retail program
 *                                 formats and then shows nobody) and every datagram sent or received (bro_xnet.c)
 * At most 400 watch lines, so a word that changes every frame doesn't fill the log. Off unless the variable is set. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "bro_mp_trace.h"

enum { MAX_WATCH = 32, MAX_LINES = 400 };

static uint32_t s_address[MAX_WATCH], s_value[MAX_WATCH];
static int s_count = -1, s_lines;
static unsigned long s_frame;

static float as_float(uint32_t bits)
{
    float f;

    memcpy(&f, &bits, sizeof f);
    return f;
}

static void read_list(void)
{
    const char *list = getenv("BRO_MP_WATCH");

    s_count = 0;
    while (list && *list && s_count < MAX_WATCH) {
        char *end;
        uint32_t address = (uint32_t)strtoul(list, &end, 0);

        if (end == list)
            break;
        s_address[s_count] = address;
        s_value[s_count++] = MEM32(address);
        list = *end == ',' ? end + 1 : end;
    }
}

void bro_mp_trace_frame(void)
{
    s_frame++;
    if (s_count < 0)
        read_list();
    for (int i = 0; i < s_count && s_lines < MAX_LINES; i++) {
        uint32_t now = MEM32(s_address[i]);

        if (now == s_value[i])
            continue;
        fprintf(stderr, "[watch] frame %lu 0x%08X: 0x%08X (%g) -> 0x%08X (%g), calls", s_frame, s_address[i],
                s_value[i], (double)as_float(s_value[i]), now, (double)as_float(now));
        for (uint32_t k = ICALL_TRACE_SIZE; k > 0; k--)
            fprintf(stderr, " %08X", g_icall_trace[(g_icall_trace_idx - k) & (ICALL_TRACE_SIZE - 1)]);
        fputc('\n', stderr);
        s_value[i] = now;
        s_lines++;
    }
}

/* ---- Demonware's messages ------------------------------------------------------------------------------------------ */

int bro_mp_net_log(void)
{
    static int on = -1;

    if (on < 0) {
        const char *value = getenv("BRO_NET_LOG");

        on = value && *value && *value != '0';
    }
    return on;
}

/* One printf format with its arguments on the game's stack, into out (always ended). Plain conversions only: what
 * Demonware uses is %d %i %u %x %X %c %s %p %f, with flags, a width and a precision but no '*'. */
static void format_guest(char *out, size_t room, uint32_t format, uint32_t args)
{
    size_t used = 0;

    for (char c; used + 1 < room && (c = (char)MEM8(format)) != 0; format++) {
        char spec[24], piece[256];
        size_t n = 0;

        if (c != '%') {
            out[used++] = c;
            continue;
        }
        do
            spec[n++] = (char)MEM8(format++);
        while (n < sizeof spec - 4 && MEM8(format) && strchr("-+ #0123456789.l", MEM8(format)));
        c = (char)MEM8(format);
        if (!c)
            break;
        while (n > 1 && spec[n - 1] == 'l')
            n--;
        spec[n] = c;
        spec[n + 1] = 0;
        piece[0] = 0;
        if (c == '%') {
            strcpy(piece, "%");
        } else if (strchr("diuxXc", c)) {
            snprintf(piece, sizeof piece, spec, MEM32(args));
            args += 4u;
        } else if (strchr("feEgG", c)) {
            uint64_t bits = MEM32(args) | (uint64_t)MEM32(args + 4u) << 32;
            double value;

            memcpy(&value, &bits, sizeof value);
            snprintf(piece, sizeof piece, spec, value);
            args += 8u;
        } else if (c == 's') {
            char text[200];
            uint32_t from = MEM32(args), k = 0;

            for (; from && k + 1u < sizeof text && MEM8(from + k); k++)
                text[k] = (char)MEM8(from + k);
            text[k] = 0;
            snprintf(piece, sizeof piece, spec, from ? text : "(null)");
            args += 4u;
        } else {
            snprintf(piece, sizeof piece, "0x%08X", MEM32(args));
            args += 4u;
        }
        for (n = 0; piece[n] && used + 1 < room; n++)
            out[used++] = piece[n];
    }
    out[used] = 0;
}

/* 0x000D52B0(place, channel, format, ...): place +0x00 file, +0x04 function, +0x08 line, +0x0C level ("dw/err") */
void bro_mp_demonware_log(void)
{
    if (bro_mp_net_log()) {
        uint32_t place = MEM32(g_esp + 4u), file = MEM32(place), level = MEM32(place + 12u);
        char text[700];

        format_guest(text, sizeof text, MEM32(g_esp + 12u), g_esp + 16u);
        fprintf(stderr, "[%s] %s (%s:%u)\n", level ? (const char *)XBOX_PTR(level) : "dw", text,
                file ? (const char *)XBOX_PTR(file) : "?", MEM32(place + 8u));
    }
    g_esp += 4u;    /* ret: the caller drops the arguments */
}
