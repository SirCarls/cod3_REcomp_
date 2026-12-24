/* Big Red One: is the program in the game's folder the one this build was translated from? [portable-1221] 2026-12-22
 *
 * The World disc, the Collector's Edition and the European disc hold different programs under the same names. With
 * another disc's program beside this build the translated code reads the wrong addresses, so the game stops here with
 * a message instead. The setup tool writes down which program it translated, next to the translated C
 * (c3w/disc_programs.py). */
#if defined(BRO_MP)
#define BRO_PROGRAM "bromp"
#define XPLAT_DISC_PROGRAM_FILE "bromp_disc_program.inc"
#else
#define BRO_PROGRAM "bro"
#define XPLAT_DISC_PROGRAM_FILE "bro_disc_program.inc"
#endif

#include <xplat/disc_program_start.h>

#include "bro_disc_program.h"
#include "bro_log.h"

void bro_check_disc_program(const char *path, const void *bytes, size_t size)
{
    xplat_check_disc_program(BRO_PROGRAM, &xplat_this_disc_program, path, bytes, size, bro_log_stop);
}
