/* xplat/disc_program_start.h: a game stops before it starts when the program in its folder is another edition's
 * (xplat/disc_program.h). [portable-1221] 2026-12-22
 *
 * Without this the wrong file gave a crash minutes later, and people looked for the fault in the port. The stop comes
 * before the window opens: the message goes to stderr and into a message box, and the program ends with exit code 6,
 * so a launcher or a test tells it from other ends (4 is "graphics can't start").
 *
 * XPLAT_NO_MESSAGE_BOX=1 (environment): no box, for runs nobody watches.
 * XPLAT_ANY_DISC_PROGRAM=1: start all the same, for work on the port itself. */
#ifndef XPLAT_DISC_PROGRAM_START_H
#define XPLAT_DISC_PROGRAM_START_H

#include <stdio.h>
#include <stdlib.h>

#include <SDL3/SDL_messagebox.h>

#include <xplat/disc_program.h>
#include <xplat/game_title.h>

#ifdef __cplusplus
extern "C" {
#endif

#define XPLAT_EXIT_OTHER_DISC 6
#define XPLAT_DISC_PROGRAM_MESSAGE 2048

static inline int xplat_environment_says_yes(const char *name)
{
    const char *value = getenv(name);
    return value != NULL && value[0] == '1';
}

/* Shows the message and ends the program at once (nothing of the game runs yet that would have to be closed).
 * close_log (or NULL): a game that hands its log's lines to a thread of its own writes them out there first, because
 * _Exit ends the thread where it is. */
static inline void xplat_stop_for_other_disc(const char *program_name, const char *message, void (*close_log)(void))
{
    fprintf(stderr, "[%s] %s\n", program_name, message);
    fflush(stderr);
    if (close_log)
        close_log();
    if (!xplat_environment_says_yes("XPLAT_NO_MESSAGE_BOX"))
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, xplat_game_title(program_name), message, NULL);
    _Exit(XPLAT_EXIT_OTHER_DISC);
}

/* For a game that has the file in memory already (Big Red One, Finest Hour): stops when it doesn't fit. */
static inline void xplat_check_disc_program(const char *program_name, const xplat_disc_program *program,
                                            const char *path, const void *bytes, size_t size,
                                            void (*close_log)(void))
{
    char sha1[XPLAT_SHA1_TEXT], message[XPLAT_DISC_PROGRAM_MESSAGE];

    if (!program->file) {
        printf("[%s] this build doesn't say which disc it was made from; nothing compared\n", program_name);
        return;
    }
    xplat_sha1(bytes, size, sha1);
    if (xplat_disc_program_fits(program, sha1)) {
        printf("[%s] %s: %s\n", program_name, program->file, xplat_disc_edition_of(program, sha1)->name);
        return;
    }
    fprintf(stderr, "[%s] %s has SHA-1 %s; this build was made from %s\n", program_name, path, sha1,
            program->editions[0].sha1);
    if (xplat_environment_says_yes("XPLAT_ANY_DISC_PROGRAM"))
        return;
    xplat_disc_program_message(message, sizeof message, xplat_game_title(program_name), path, program, sha1);
    xplat_stop_for_other_disc(program_name, message, close_log);
}

#ifdef __cplusplus
}
#endif

#endif
