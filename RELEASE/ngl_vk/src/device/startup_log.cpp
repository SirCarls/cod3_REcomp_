// The timed log of the renderer's start (see startup_log.h).
#include "startup_log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

namespace {

void StartupLog::step(const char *what)
{
    struct timespec wall;
    struct tm local;
    time_t seconds;
    uint64_t since;

    if (!on_)
        return;
    since = monotonic_clock_ns() - began_ns_;
    timespec_get(&wall, TIME_UTC);
    seconds = wall.tv_sec;
#if defined(_WIN32)
    if (localtime_s(&local, &seconds))
#else
    if (!localtime_r(&seconds, &local))
#endif
        memset(&local, 0, sizeof local);
    fprintf(stderr, "[ngl_vk] start: %s at %.0f ms (%02d:%02d:%02d.%03d)\n", what, (double)since / 1e6, local.tm_hour,
            local.tm_min, local.tm_sec, (int)(wall.tv_nsec / 1000000));
    fflush(stderr);
}

void StartupLog::begin(const char *which, uint32_t width, uint32_t height)
{
    const char *asked = getenv("NGL_VK_START_LOG");

    on_ = !(asked && asked[0] == '0');
    if (!on_)
        return;
    began_ns_ = monotonic_clock_ns();
    fprintf(stderr, "[ngl_vk] start: %s, %u x %u (NGL_VK_START_LOG=0: no start lines)\n", which, width, height);
    step("began; the loader");
}

void StartupLog::end(int result)
{
    step(result == 0 ? "done" : "failed (the start gives -1)");
    on_ = false;
}

}  // namespace
