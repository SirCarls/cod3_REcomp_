/* [glyphs-1221] 2026-12-21 The spoken line's subtitle on every drawing, not only on those that follow an update
 * (fh_subtitle.c). */
#ifndef FH_SUBTITLE_H
#define FH_SUBTITLE_H

/* Before each in-play drawing (0x000DCB90). follows_update: 0 for a drawing with no update since the last one. */
void fh_subtitle_before_drawing(int follows_update);

/* In place of a drawing left out because the same frame updates again (fh_frame_split.c). */
void fh_subtitle_drawing_left_out(void);

#endif
