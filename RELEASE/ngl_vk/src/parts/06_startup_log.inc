/* Part of ngl_vk.cpp (included there, in order). What is left of this part is the wall clock below; the timed log
 * of the renderer's start, which was here, is the StartupLog class (../device/startup_log.h) since step 3. */

/* side219: a clock for timing waits (timespec_get: C11, on Linux and on Windows alike). */
static uint64_t now_ns(void)
{
    struct timespec now;

    timespec_get(&now, TIME_UTC);
    return (uint64_t)now.tv_sec * 1000000000ull + (uint64_t)now.tv_nsec;
}
