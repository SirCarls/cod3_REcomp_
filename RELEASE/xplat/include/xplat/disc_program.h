/* xplat/disc_program.h: is the program in the game's folder the one this build was translated from?
 * [portable-1221] 2026-12-22
 *
 * A game's C comes from the program on one disc (default.xex, default.xbe, ...). The same game's other editions hold
 * other programs, and such a file beside this build gives a crash or a wrong picture, never a clear word. So the setup
 * tool writes down which program it translated, in <program>_disc_program.inc beside the translated code
 * (c3w/disc_programs.py), and the game compares the file in its folder before it starts:
 *
 *     #define XPLAT_DISC_PROGRAM_FILE "generated/cod4_disc_program.inc"
 *     #include <xplat/disc_program.h>          // xplat_this_disc_program: the file and its editions
 *
 * Code translated by hand has no such file; then there is nothing to compare. Some editions differ only in a date or a
 * signature and hold the same code: they fit as well, and the list says so. What a game does when the file doesn't
 * fit: xplat/disc_program_start.h. Header only, C and C++. */
#ifndef XPLAT_DISC_PROGRAM_H
#define XPLAT_DISC_PROGRAM_H

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include <xplat/sha1.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct xplat_disc_edition {
    const char *sha1;       /* the file's checksum, 40 lower-case digits */
    const char *name;       /* "Call of Duty 3 (Germany)" */
    int fits;               /* 1: the same program code as this build's */
} xplat_disc_edition;

typedef struct xplat_disc_program {
    const char *file;                       /* its name in the game's folder; NULL: not written down */
    const xplat_disc_edition *editions;     /* the first is the one this build was translated from */
    size_t edition_count;
} xplat_disc_program;

/* The edition a checksum belongs to, or NULL when the list doesn't hold it. */
static inline const xplat_disc_edition *xplat_disc_edition_of(const xplat_disc_program *program, const char *sha1)
{
    size_t i;

    for (i = 0; i < program->edition_count; i++)
        if (strcmp(program->editions[i].sha1, sha1) == 0)
            return &program->editions[i];
    return NULL;
}

/* 1 when a file with this checksum can be used with this build. Also 1 when nothing was written down to compare. */
static inline int xplat_disc_program_fits(const xplat_disc_program *program, const char *sha1)
{
    const xplat_disc_edition *edition;

    if (!program->file || program->edition_count == 0)
        return 1;
    edition = xplat_disc_edition_of(program, sha1);
    return edition != NULL && edition->fits;
}

/* What the player reads when it doesn't fit. */
static inline void xplat_disc_program_message(char *text, size_t size, const char *game, const char *path,
                                              const xplat_disc_program *program, const char *sha1)
{
    const xplat_disc_edition *found = xplat_disc_edition_of(program, sha1);

    snprintf(text, size,
             "%s can't start: the game files in its folder are from another edition of the disc.\n\n"
             "Built from: %s\n"
             "In the game folder: %s\n\n"
             "Put the files of the first disc back, or build the game again with the setup tool from the disc you want "
             "to play.\n\n"
             "File: %s",
             game, program->editions[0].name,
             found ? found->name : "no disc this build knows (the file may be changed or damaged)", path);
}

#ifdef __cplusplus
}
#endif

/* The program this build was translated from, when the setup tool wrote it down. */
#if defined(XPLAT_DISC_PROGRAM_FILE)
#if __has_include(XPLAT_DISC_PROGRAM_FILE)
#include XPLAT_DISC_PROGRAM_FILE
#else
static const xplat_disc_program xplat_this_disc_program = {NULL, NULL, 0};
#endif
#endif

#endif
