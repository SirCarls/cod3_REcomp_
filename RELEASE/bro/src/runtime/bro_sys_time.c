/* [waw-decomp/bro1] 2026-12-01 the game's millisecond clock, exact (bro_sys_time.h). Same on the Linux and Windows
 * builds: the runtime's xbox_ReadTimeStampCounter is the host clock on both. */
#include <stdint.h>

#include "recomp_types.h"
#include "xbox_memory_layout.h"
#include "bro_sys_time.h"

#define SYS_TSC_NEED_BASE   0x008FEF19u /* byte: 1 until Sys_Milliseconds' first call takes the base */
#define SYS_TSC_BASE        0x0098B7F8u /* 64-bit time stamp at that first call */
#define SYS_MS_PER_TICK     0x0083ED64u /* float: the game's milliseconds a tick */

static double last_exact_ms;

void bro_sys_time_record(uint64_t ticks)
{
    last_exact_ms = (double)(int64_t)ticks * (double)MEMF(SYS_MS_PER_TICK);
}

double bro_sys_milliseconds_exact(void)
{
    return last_exact_ms;
}

double bro_sys_now_ms(void)
{
    uint64_t base;

    if (MEM8(SYS_TSC_NEED_BASE))
        return 0.0;
    base = (uint64_t)MEM32(SYS_TSC_BASE) | ((uint64_t)MEM32(SYS_TSC_BASE + 4) << 32);
    return (double)(int64_t)(xbox_ReadTimeStampCounter() - base) * (double)MEMF(SYS_MS_PER_TICK);
}
