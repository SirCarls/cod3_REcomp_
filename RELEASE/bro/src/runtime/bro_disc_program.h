/* Big Red One: is the program in the game's folder the one this build was translated from? (bro_disc_program.c)
 * [portable-1221] 2026-12-22 */
#pragma once

#include <stddef.h>

/* path: the program file as the player sees it; bytes, size: all of it. Returns when it fits. Otherwise says in a
 * message box which disc the build needs, and ends the program. */
void bro_check_disc_program(const char *path, const void *bytes, size_t size);
