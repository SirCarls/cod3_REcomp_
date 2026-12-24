/* [waw-decomp/bro1] 2026-12-07 BRO_CMD_PER_STEP: one drawn frame's view-angle change handed to the frame's game
 * updates, each update's piece in proportion to its length.
 *
 * The same maths as Call of Duty 3's port (rexglue-native thread2, helpers/turretaim TURRETAIM.md section 6b and its
 * draft cmd_split.h), written here for BRO so both games split a frame the same way:
 *   piece_i = floor(D * C_i / S + r) - floor(D * C_(i-1) / S + r)
 * D the frame's change (usercmd angle units, 65536 a turn), C_i the sum of the first i update lengths, S all of them,
 * r the carried part of a unit in [0, 1). The pieces add up to floor(D + r); r becomes (D + r) - floor(D + r).
 * Each piece is within one unit of D * span_i / S. No clamp of its own: the game's own limits (the mounted gun's
 * 300 degrees a second, its arc) act on each piece in the update it belongs to.
 *
 * In BRO the usercmd's angles are already whole units, so D is whole and r stays 0: the last piece ends exactly on the
 * frame's own angle. The carry is kept so the maths is the same as CoD3's (whose D comes from the mouse, not whole). */
#ifndef BRO_CMD_SPLIT_H
#define BRO_CMD_SPLIT_H

#include <math.h>
#include <stdint.h>

struct bro_cmd_carry {
    double fraction;    /* in [0, 1): the part of a unit not yet handed out */
};

/* cumulative[i] = floor(D * C_i / S + r): where the angle stands after update i, from the frame's start (the pieces
 * are the differences). Returns 0 and writes nothing when count <= 0 or the lengths add up to 0 or less. */
static inline int bro_cmd_split_cumulative(double delta_units, const int32_t *spans_ms, int count,
                                            int32_t *cumulative, struct bro_cmd_carry *carry)
{
    int64_t total = 0, prefix = 0;
    double r, end;
    int i;

    for (i = 0; i < count; i++)
        total += spans_ms[i];
    if (count <= 0 || total <= 0)
        return 0;
    r = carry->fraction;
    for (i = 0; i < count; i++) {
        prefix += spans_ms[i];
        cumulative[i] = (int32_t)floor(delta_units * (double)prefix / (double)total + r);
    }
    /* [waw-decomp/bro1] 2026-12-07 ps4fix: the end and the carry from one floor. In doubles (D * S) / S + r can floor
     * one below floor(D + r) when D + r is within an ulp of a whole unit (e.g. D 345339.2656, S 29207, r 0.7344), so
     * the pieces would hand out one unit less than the carry counts. A whole D is exact either way (BRO: no change). */
    end = floor(delta_units + r);
    cumulative[count - 1] = (int32_t)end;
    carry->fraction = (delta_units + r) - end;
    return 1;
}

/* The same as pieces (each update's own part), for the test and the log. */
static inline int bro_cmd_split_pieces(double delta_units, const int32_t *spans_ms, int count, int32_t *pieces,
                                        struct bro_cmd_carry *carry)
{
    int32_t previous = 0;   /* floor(r) = 0 */
    int i;

    if (!bro_cmd_split_cumulative(delta_units, spans_ms, count, pieces, carry))
        return 0;
    for (i = 0; i < count; i++) {
        const int32_t at = pieces[i];

        pieces[i] = at - previous;
        previous = at;
    }
    return 1;
}

#endif
