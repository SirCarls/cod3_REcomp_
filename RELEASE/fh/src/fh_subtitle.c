/* [glyphs-1221] 2026-12-21 Finest Hour's subtitles on every drawing (owner: "it flickers, likely fps based issue").
 *
 * What the game does (read from its code): the HUD (its address is kept at 0x003B5C20) holds the spoken line as a
 * pointer to its text (+0xF198) and the speaker's name (+0xF1A0). Each update sets the pointer again while the line's
 * sound plays (0x0006B800 -> 0x00069F30 -> 0x000B3990 -> 0x000A9740). Each drawing shows the line and then sets the
 * pointer to 0 (0x000A84E0, at 0x000A88CA): an update that sets nothing takes the subtitle down. On the console every
 * drawing followed an update, so the line stayed up.
 *
 * What went wrong: above 66.7 frames a second the port updates 60 times a second and draws every frame
 * (fh_frame_clock.c, game.fixed_step_above_60). A drawing with no update before it found the pointer at 0 and had no
 * subtitle: at 144 frames a second more than half of them, so it flickered.
 *
 * What this does: a drawing that follows an update notes the line it was given, before the drawing takes it down. A
 * drawing without an update is given that same line. The next update decides again, so a line still ends when the
 * game ends it, and with an update before every drawing nothing changes.
 *
 * Below 60 frames a second a frame runs several updates and draws after the last (fh_frame_split.c). A drawing left
 * out takes the line down too, so the last update alone decides, as on the console.
 *
 * The text and the name are kept as copies: the drawing puts the name through the language's table in place, and a
 * caller's text need only last until the drawing after its update.
 *
 * FH_HELD_SUBTITLE=0 is the behaviour before this, to compare. FH_SUBTITLE_LOG=1 counts, for each line, the drawings
 * that showed it and those that didn't while it was up. */
#include "fh_subtitle.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"           /* MEM32: guest memory */
#include "xbox_memory_layout.h"     /* XBOX_PTR, xbox_HeapAlloc */

#define HUD                 0x003B5C20u     /* the HUD's address, 0 when there is none */
#define HUD_LINE            0xF198u         /* pointer to the spoken line's text, 0 for none */
#define HUD_SPEAKER         0xF1A0u         /* the speaker's name */
#define SPEAKER_BYTES       0x40u           /* what 0x000A9740 clears for it */
#define LINE_BYTES          0x400u          /* the drawing's own room for a line (its stack at +0x34..+0x434) */

struct spoken_line {
    uint32_t hud;                   /* the HUD it was set in, 0: no line up */
    uint32_t text;                  /* guest copy of the line, made on first use */
    uint8_t speaker[SPEAKER_BYTES];
};

struct line_count {
    unsigned long shown, missing;   /* drawings since the line went up */
};

static struct spoken_line line;
static struct line_count count;

static int switched(const char *name, int otherwise)
{
    const char *value = getenv(name);

    return value && value[0] ? strcmp(value, "0") != 0 : otherwise;
}

/* The line the update has just given the HUD, or none. */
static void note_line(uint32_t hud)
{
    const uint32_t text = hud ? MEM32(hud + HUD_LINE) : 0;

    line.hud = 0;
    if (!text)
        return;
    if (!line.text && !(line.text = xbox_HeapAlloc(LINE_BYTES, 16)))
        return;                     /* no guest memory: as before this file */
    if (text != line.text)
        snprintf((char *)XBOX_PTR(line.text), LINE_BYTES, "%s", (const char *)XBOX_PTR(text));
    memcpy(line.speaker, (const void *)XBOX_PTR(hud + HUD_SPEAKER), SPEAKER_BYTES);
    line.hud = hud;
}

static void give_line_again(uint32_t hud)
{
    if (!hud || hud != line.hud || MEM32(hud + HUD_LINE))
        return;
    memcpy((void *)XBOX_PTR(hud + HUD_SPEAKER), line.speaker, SPEAKER_BYTES);
    MEM32(hud + HUD_LINE) = line.text;
}

static void count_drawing(uint32_t hud, int follows_update)
{
    const int shown = hud && MEM32(hud + HUD_LINE) != 0;

    if (shown)
        count.shown++;
    else if (!follows_update && count.shown)
        count.missing++;
    else if (count.shown) {         /* an update without the line: it is over */
        fprintf(stderr, "[fh] subtitle: a line was up for %lu drawings, missing from %lu of them\n",
                count.shown + count.missing, count.missing);
        memset(&count, 0, sizeof count);
    }
}

static int held_on(void)
{
    static int on = -1;

    if (on < 0)
        on = switched("FH_HELD_SUBTITLE", 1);
    return on;
}

void fh_subtitle_drawing_left_out(void)
{
    const uint32_t hud = MEM32(HUD);

    if (!held_on())
        return;
    note_line(hud);
    if (hud)
        MEM32(hud + HUD_LINE) = 0;
}

void fh_subtitle_before_drawing(int follows_update)
{
    static int log = -1;
    const uint32_t hud = MEM32(HUD);

    if (log < 0)
        log = switched("FH_SUBTITLE_LOG", 0);
    if (held_on() && follows_update)
        note_line(hud);
    else if (held_on())
        give_line_again(hud);
    if (log)
        count_drawing(hud, follows_update);
}
