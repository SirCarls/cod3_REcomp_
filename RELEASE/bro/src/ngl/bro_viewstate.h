/* [waw-decomp/bro1] 2026-12-01 BRO_VIEWSTATE_CHECK=1: the P9 check (proof/FLICKER-PATTERNS.md, P9).
 *
 * P9 is a value that belongs to one view, pass, frame or thread kept in one program-wide slot, which another view,
 * pass, frame or thread writes before the first one's reader has read it (in Call of Duty 3 a value set while frame
 * N+1 was being prepared was taken and cleared while frame N was still drawing). Each slot has a struct
 * bro_viewstate_slot beside it in the file that owns it. A writer tags it with its view (a scene's address, a
 * texture's, 0), its pass (BRO_PASS_*), the frame (bro_viewstate_frame) and its thread (BRO_THREAD_*). A reader, or a
 * second writer that would overwrite another's value, compares the tag with its own and calls
 * bro_viewstate_mismatch_kind with the kind: wrong view (or pass), wrong frame or wrong thread. Each kind is counted
 * apart; one line per slot at most every BRO_VIEWSTATE_EVERY frames:
 *   [viewstate] <slot> frame <n>: <kind>: <what> (since the last line: view <a>, frame <b>, thread <c>)
 * and at exit one summary line per slot that was ever touched:
 *   [viewstate] summary <slot>: wrong view <a>, wrong frame <b>, wrong thread <c>
 * Off (the default) every check is one branch on bro_viewstate_mode; nothing is tagged or counted.
 * The mode, the frame count, the slots' list and the summary live in ngl_frame_clock.c (the frame ends there). */
#ifndef BRO_VIEWSTATE_H
#define BRO_VIEWSTATE_H

#include <stdint.h>
#include <stdio.h>

extern int bro_viewstate_mode;              /* -1: not read yet, 0: off, 1: on (BRO_VIEWSTATE_CHECK=1) */
extern unsigned long bro_viewstate_frame;   /* frames ended so far (ngl_frame_clock_end_frame) */
int bro_viewstate_read_mode(void);

#define BRO_VIEWSTATE_EVERY 600ul           /* N: a slot logs at most once in this many frames */

enum {
    BRO_PASS_ADD = 1,       /* the game's frame: lists built (nglListAddMesh, effects' nodes rendered) */
    BRO_PASS_RENDER,        /* ngl_present_frame: the picture made from the lists */
    BRO_PASS_GAME,          /* the game's own update or input, outside the lists */
    BRO_PASS_AUDIO          /* SDL's audio thread (bro_sound.c's mix) */
};
enum { BRO_THREAD_MAIN = 1, BRO_THREAD_AUDIO, BRO_THREAD_WRITER };
enum { BRO_MISMATCH_VIEW, BRO_MISMATCH_FRAME, BRO_MISMATCH_THREAD, BRO_MISMATCH_KINDS };

struct bro_viewstate_slot {
    const char *name;
    unsigned long frame;    /* the frame of the last tagged write (frame + 1, so 0 is never) */
    uint32_t view, pass, thread;    /* the last writer's */
    unsigned long since[BRO_MISMATCH_KINDS], total[BRO_MISMATCH_KINDS];
    unsigned long logged_frame;
    int logged, listed;
    struct bro_viewstate_slot *next;    /* the list the summary walks (ngl_frame_clock.c) */
};

void bro_viewstate_list(struct bro_viewstate_slot *s);     /* ngl_frame_clock.c: once per slot, for the summary */

static inline int bro_viewstate_on(void)
{
    return bro_viewstate_mode > 0 || (bro_viewstate_mode < 0 && bro_viewstate_read_mode());
}

static inline void bro_viewstate_write_on(struct bro_viewstate_slot *s, uint32_t view, uint32_t pass,
                                          uint32_t thread)
{
    if (!s->listed)
        bro_viewstate_list(s);
    s->frame = bro_viewstate_frame + 1u;
    s->view = view;
    s->pass = pass;
    s->thread = thread;
}

/* a write on the main thread (all but the audio thread's) */
static inline void bro_viewstate_write(struct bro_viewstate_slot *s, uint32_t view, uint32_t pass)
{
    bro_viewstate_write_on(s, view, pass, BRO_THREAD_MAIN);
}

/* 1 when the slot was written in this frame (so its tag is this frame's). */
static inline int bro_viewstate_this_frame(const struct bro_viewstate_slot *s)
{
    return s->frame == bro_viewstate_frame + 1u;
}

/* The frame the last write was made in (valid when s->frame is not 0). */
static inline unsigned long bro_viewstate_written_frame(const struct bro_viewstate_slot *s)
{
    return s->frame - 1u;
}

/* A mismatch of a kind: counted, and logged with what (made by the caller) when the slot hasn't logged for N frames.
 * Main thread only (the audio thread's own mismatches are counted there and handed over, bro_sound.c). */
static inline void bro_viewstate_mismatch_kind(struct bro_viewstate_slot *s, int kind, const char *what)
{
    static const char *const kinds[BRO_MISMATCH_KINDS] = { "wrong view", "wrong frame", "wrong thread" };

    if (!s->listed)
        bro_viewstate_list(s);
    s->since[kind]++;
    s->total[kind]++;
    if (!s->logged || bro_viewstate_frame - s->logged_frame >= BRO_VIEWSTATE_EVERY) {
        fprintf(stderr, "[viewstate] %s frame %lu: %s: %s (since the last line: view %lu, frame %lu, thread %lu)\n",
                s->name, bro_viewstate_frame, kinds[kind], what, s->since[BRO_MISMATCH_VIEW],
                s->since[BRO_MISMATCH_FRAME], s->since[BRO_MISMATCH_THREAD]);
        s->logged = 1;
        s->logged_frame = bro_viewstate_frame;
        s->since[0] = s->since[1] = s->since[2] = 0;
    }
}

/* A wrong-view (or wrong-pass) mismatch, as the first version's checks report. */
static inline void bro_viewstate_mismatch(struct bro_viewstate_slot *s, const char *what)
{
    bro_viewstate_mismatch_kind(s, BRO_MISMATCH_VIEW, what);
}

/* A read by (view, pass): a mismatch when this frame's last write came from another view or pass. */
static inline int bro_viewstate_read(struct bro_viewstate_slot *s, uint32_t view, uint32_t pass)
{
    return bro_viewstate_this_frame(s) && (s->view != view || s->pass != pass);
}

/* A read that wants the write of frame `wanted`: a mismatch when the slot holds another frame's. */
static inline int bro_viewstate_read_frame(const struct bro_viewstate_slot *s, unsigned long wanted)
{
    return s->frame && bro_viewstate_written_frame(s) != wanted;
}

#endif
