/* Finest Hour: is the program in the game's folder the one this build was translated from? [portable-1221] 2026-12-22
 *
 * The game's two discs hold different programs under the same name. With the other disc's program beside this build
 * the translated code reads the wrong addresses, so the game stops here with a message instead. The setup tool writes
 * down which program it translated, next to the translated C (c3w/disc_programs.py). */
#define XPLAT_DISC_PROGRAM_FILE "fh_disc_program.inc"

#include <xplat/disc_program_start.h>

#include "fh_console.h"
#include "fh_disc_program.h"

void fh_check_disc_program(const char *path, const void *bytes, size_t size)
{
    xplat_check_disc_program("fh", &xplat_this_disc_program, path, bytes, size,
                             fh_console_end_log_copy);
}
