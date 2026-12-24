/* [waw-decomp/bro1-native1] 2026-12-15 The multiplayer program only: every message another player's game sends comes in
 * here, MPPeer's message handler (0x0016ECB0, the one entry in its vtable at 0x003CF354), natively.
 *
 * The game takes the message's type, a byte from the network, as an index into the handler table the MPPeer
 * constructor fills (types 0x1E to 0x59: a method's address and its this-offset, 8 bytes each from +0x26A8). It never
 * checks the type, so a type outside that range called whatever the memory beside the table held
 * (proof/MP-SECURITY.md). Here such a message is refused, as the game refuses one without a handler.
 *
 * It also has no limit on how many messages one player can send. Here each connection has a budget that refills with
 * real time, never with frames, so the frame rate of either side doesn't matter.
 *
 * The messages' values go through one bit reader (0x000D4130), and the game's handlers drop a message when a read
 * fails. Some use a value as a table index without checking it, so the reader refuses a bad one at those reads:
 * a weapon number is a signed byte into bg_weaponDefs (bg_lastWeaponIndex + 1 of them, in a table of 92), an
 * item a signed byte into bg_itemlist, a player's slot 0 to 16 where there are 16 (16 is the game's "no player"), and
 * type 44 writes a word through a 32-bit index.
 *
 * Received message: +0 the bdMessage (+8 its type byte), +4 the bdConnection it came from. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "recomp_types.h"
#include "bro_mp_peer.h"
#include "bro_mp_trace.h"

#define TYPE_FIRST          0x1Eu
#define TYPE_LAST           0x59u
#define HANDLERS            0x26A8u
#define MESSAGE_TYPE        0x08u

#define PLAYERS             16
#define LOCAL_PLAYERS       8
#define MESSAGES_A_SECOND   200.0   /* the busiest player seen sends 14 (BRO_NET_LOG prints each peak) */
#define MESSAGES_AT_ONCE    400.0   /* joining sends a burst */

static struct sender {
    uint32_t connection;
    double budget, last;            /* messages it may still send; the time that was worked out */
    double second;                  /* the running second's start, for the log */
    uint32_t in_second, peak, refused;
} senders[PLAYERS];

static uint32_t current_type;      /* the message being handled, 0 outside the handlers */

static double seconds_now(void)
{
    struct timespec t;

    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}

static struct sender *sender_of(uint32_t connection, double now)
{
    struct sender *oldest = &senders[0];

    for (int i = 0; i < PLAYERS; i++) {
        if (senders[i].connection == connection)
            return &senders[i];
        if (senders[i].last < oldest->last)
            oldest = &senders[i];
    }
    *oldest = (struct sender){ .connection = connection, .budget = MESSAGES_AT_ONCE, .last = now, .second = now };
    return oldest;
}

static int within_budget(uint32_t connection, uint32_t type)
{
    double now = seconds_now();
    struct sender *s = sender_of(connection, now);

    s->budget += (now - s->last) * MESSAGES_A_SECOND;
    if (s->budget > MESSAGES_AT_ONCE)
        s->budget = MESSAGES_AT_ONCE;
    s->last = now;
    if (now - s->second >= 1.0) {
        if (s->in_second > s->peak) {
            s->peak = s->in_second;
            if (bro_mp_net_log())
                fprintf(stderr, "[peer] connection %08X: busiest second so far %u messages\n", connection, s->peak);
        }
        s->second = now;
        s->in_second = 0;
    }
    s->in_second++;
    if (s->budget < 1.0) {
        if (s->refused++ % 1000u == 0)
            fprintf(stderr, "[peer] a player sends too many messages (over %.0f a second); dropped type %02X, %u so far\n",
                    MESSAGES_A_SECOND, type, s->refused);
        return 0;
    }
    s->budget -= 1.0;
    return 1;
}

/* bool MPPeer::onMessage(bdReceivedMessage *received): this in ecx, ret 4 */
void bro_mp_peer_message(void)
{
    uint32_t peer = g_ecx, received = MEM32(g_esp + 4u), message = MEM32(received);
    uint32_t type = message ? MEM8(message + MESSAGE_TYPE) : 0, handler = 0, row;
    recomp_func_t fn = 0;

    if (type < TYPE_FIRST || type > TYPE_LAST) {
        fprintf(stderr, "[peer] message type %02X refused: the game has no handler for it\n", type);
    } else if (within_budget(MEM32(received + 4u), type)) {
        row = peer + HANDLERS + 8u * (type - TYPE_FIRST);
        handler = MEM32(row);
        fn = handler ? recomp_lookup(handler) : 0;
        if (fn) {
            uint32_t sp = g_esp, outer = current_type;

            current_type = type;

            g_ecx = peer + MEM32(row + 4u);
            g_esp -= 4u;
            MEM32(g_esp) = received;
            g_esp -= 4u;
            MEM32(g_esp) = 0x0016ECEAu;     /* the return address, as in the game's own call */
            fn();
            g_esp = sp;
            current_type = outer;
        }
    }
    g_eax = (g_eax & 0xFFFFFF00u) | (fn ? 1u : 0u);
    g_esp += 8u;    /* ret 4 */
}

/* bdBitBuffer: +0x08 its bytes, +0x10 how many, +0x18 the next bit, +0x1C set when a read ran past the end */
#define BITS_DATA           0x08u
#define BITS_SIZE           0x10u
#define BITS_AT             0x18u
#define BITS_PAST_END       0x1Cu

#define WEAPON_DEFS         0x004B2DC0u     /* bg_weaponDefs */
#define LAST_WEAPON         0x004B2DBCu     /* bg_lastWeaponIndex */
#define WEAPON_CLASS        0x94u           /* 1 grenade, 2 projectile: the two the fire message may carry */

/* The weapon whose number was just read, or 0 when there is no such weapon */
static uint32_t weapon_def(uint32_t number)
{
    if (number > MEM32(LAST_WEAPON) || number > 0x7Fu || !MEM32(WEAPON_DEFS))
        return 0;
    return MEM32(MEM32(WEAPON_DEFS) + 4u * number);
}

/* Whether the value read for the call that returns to caller may be used. out: where it was stored. */
static int value_allowed(uint32_t caller, uint32_t out)
{
    uint32_t def;

    switch (caller) {
    case 0x0018760Cu:       /* type 29, a thrown or fired weapon: the game stops in its debugger for any other class */
        def = weapon_def(MEM8(out));
        return def && (MEM32(def + WEAPON_CLASS) == 1 || MEM32(def + WEAPON_CLASS) == 2);
    case 0x00182853u:       /* type 33, a hit effect */
    case 0x00187C9Au:       /* type 49, a projectile from a seat */
        return weapon_def(MEM8(out)) != 0;
    case 0x00185083u:       /* type 2A, damage: the number counts only when a later flag says so, so a bad one is "none" */
        if (!weapon_def(MEM8(out)))
            MEM8(out) = 0;
        return 1;
    case 0x000D4656u:       /* inside the ranged reader: its own caller is past 4 saved registers and 16 bytes */
        switch (MEM32(g_esp + 0x2Cu)) {
        case 0x00173D1Bu:       /* types 20 and 22, the slot a player takes */
            return MEM8(out) < PLAYERS;
        case 0x0016DF2Fu:       /* a player's slot; only type 23 uses it without looking for "no player" */
            return current_type != 0x23u || MEM8(out) < PLAYERS;
        case 0x0016DEAFu:       /* a local player's slot, 0 to 8 where there are 8; these types don't look for 8 */
            return MEM8(out) < LOCAL_PLAYERS || !current_type ||
                   !strchr("\x2E\x39\x47\x48\x49\x4A\x4B", (int)current_type);
        }
        return 1;
    case 0x00175328u:       /* type 44: a 32-bit index the game writes through, into 5 words at +0x28CC; it writes even
                             * after a failed read, so the index is made a good one too */
        if (MEM32(out) < 5u)
            return 1;
        MEM32(out) = 0;
        return 0;
    case 0x00183117u:       /* types 42 and 43, a dropped item: a signed byte into bg_itemlist */
    case 0x00187820u:
        return MEM8(out) < 0x80u;
    default:
        return 1;
    }
}

/* bool bdBitBuffer::readBits(void *out, unsigned bits): this in ecx, ret 8 */
void bro_mp_read_bits(void)
{
    uint32_t buffer = g_ecx, out = MEM32(g_esp + 4u), bits = MEM32(g_esp + 8u), caller = MEM32(g_esp), to = out;
    uint32_t data = MEM32(buffer + BITS_DATA), size = MEM32(buffer + BITS_SIZE), ok = 1;

    while (bits) {
        uint32_t at = MEM32(buffer + BITS_AT), take = bits < 8u ? bits : 8u, shift = at & 7u, value;

        at >>= 3;
        if (at >= size || (shift + take > 8u && at + 1u >= size)) {
            MEM8(buffer + BITS_PAST_END) = 1;
            ok = 0;
            break;
        }
        value = MEM8(data + at);
        if (shift + take > 8u)
            value |= (uint32_t)MEM8(data + at + 1u) << 8;
        MEM8(to++) = (uint8_t)((value >> shift) & (0xFFu >> (8u - take)));
        MEM32(buffer + BITS_AT) += take;
        bits -= take;
    }
    if (ok && MEM32(g_esp + 8u) && !value_allowed(caller, out)) {
        fprintf(stderr, "[peer] a message's value %02X refused (read at %08X)\n", MEM8(out), caller);
        ok = 0;
    }
    g_eax = (g_eax & 0xFFFFFF00u) | ok;
    g_esp += 12u;   /* ret 8 */
}
