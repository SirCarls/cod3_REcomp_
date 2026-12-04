/* [acct2-bro] 2026-11-28 The game's "reboot" (a new boot of default.xbe for every level), done by starting the program
 * again with the game's launch data; and the port's level commands after a level, done the same way. See
 * bro_relaunch.c. */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* First thing in main: the exit-time hand-over (Linux starts the program again there, after the other exit work). */
void bro_relaunch_early(void);
/* After xbox_kernel_bridge_init, before the game starts: the reboot hook, and the launch data page a reboot handed
 * over (BRO_LAUNCH_PAGE) put back where XGetLaunchInfo reads it. */
void bro_relaunch_init(void);
/* The launch data page's guest address (0: the program wasn't started with one). */
uint32_t bro_relaunch_page(void);
/* A level command (map, devmap, spmap, spdevmap NAME): when a level has run in this process, the program starts
 * again with it as its command line and this doesn't return; otherwise 0. */
int bro_relaunch_level_command(const char *line);
/* [acct2-bro] 2026-11-28 bro1128 S2: SV_Map_f (0x002F3F40), the game's map, devmap and spmap commands: the stand-in
 * (bro/config/stand_in_functions.tsv) that starts the program again after a level, else runs the game's own. */
void bro_sv_map_f(void);

#ifdef __cplusplus
}
#endif
