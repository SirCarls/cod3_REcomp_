/* [waw-decomp/bro1-native1] 2026-12-15 The multiplayer program only: MPLevelLoader::run (0x00189AF0), the thread that keeps
 * the network going while a level loads.
 *
 * The game sleeps 200 ms, pumps the network and looks whether it should end, so the game's main thread, which waits
 * for this thread when the level is ready, stood still for up to 200 ms with nothing to do (the first [slow] frame at
 * every spawn, runs mpdw2, mpde, mpdg). Here the sleep is taken in short pieces and ends as soon as the thread is asked
 * to; the network is pumped as often as before. Our own disassembly; no outside code. */
#include <stdint.h>

#include "kernel.h"
#include "recomp_types.h"
#include "bro_native_rows.h"

#define PUMP_EVERY_MS       200
#define SLEEP_MS            10
#define LOADER_STOP         4u              /* MPLevelLoader: a byte, set when the thread should end */
#define MP_GAME             0x004B2FF0u     /* the game object the pump is given */

void sub_00189280(void);                    /* the pump: int least_ms (eax), object, 1 */

/* unsigned MPLevelLoader::run(void *), this in ecx, ret 4 */
void bro_mp_level_pump(void)
{
    const uint32_t loader = g_ecx, esp = g_esp, saved_esi = g_esi, saved_edi = g_edi, saved_ebx = g_ebx;

    while (!MEM8(loader + LOADER_STOP)) {
        int slept;

        for (slept = 0; slept < PUMP_EVERY_MS && !MEM8(loader + LOADER_STOP); slept += SLEEP_MS) {
            LARGE_INTEGER interval;

            interval.QuadPart = -(int64_t)SLEEP_MS * 10000;     /* relative, in 100 ns units */
            xbox_KeDelayExecutionThread((KPROCESSOR_MODE)0, 0, &interval);
        }
        if (slept < PUMP_EVERY_MS)
            break;                          /* asked to end */
        g_esp = esp - 8u;
        MEM32(g_esp) = MEM32(MP_GAME);
        MEM32(g_esp + 4u) = 1;
        g_esp -= 4u;
        MEM32(g_esp) = 0x00189B1Cu;         /* the game's return address; only the callee's ret reads it */
        g_eax = 0;
        sub_00189280();
    }
    g_esi = saved_esi;
    g_edi = saved_edi;
    g_ebx = saved_ebx;
    g_eax = 0;
    g_esp = esp + 8u;                       /* ret 4 */
}
