/* [waw-decomp/bro1] 2026-12-01 the game's millisecond clock, exact (jitter J2, PROOF-jitter.md). Kept apart from
 * bro_chop_wrappers.c (the x87 chop work, native1's) so the two don't clash: the Sys_Milliseconds wrapper there only
 * reports each call's tick count here. Time is read through the runtime's time stamp counter, the host-clock path
 * (bro/patches/xboxrecomp-host-clock.patch), so a native clock under it keeps these working. */
#pragma once

#include <stdint.h>

/* Sys_Milliseconds (0x002B1CA0) took `ticks` since its first call; the exact milliseconds are kept */
void bro_sys_time_record(uint64_t ticks);
/* the last Sys_Milliseconds, not truncated (0 before the first) */
double bro_sys_milliseconds_exact(void);
/* the game's millisecond clock now, exact (0 before Sys_Milliseconds' first call takes the base) */
double bro_sys_now_ms(void);
