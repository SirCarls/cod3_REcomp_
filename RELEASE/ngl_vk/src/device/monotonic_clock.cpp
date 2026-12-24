// A clock that only runs forward (see monotonic_clock.h).
#include "monotonic_clock.h"

#include <time.h>
#if defined(_WIN32)
#include <windows.h>
#endif

namespace {

uint64_t monotonic_clock_ns()
{
#if defined(_WIN32)
    LARGE_INTEGER count, frequency;

    QueryPerformanceCounter(&count);
    QueryPerformanceFrequency(&frequency);
    return (uint64_t)(count.QuadPart / frequency.QuadPart) * 1000000000ull +
           (uint64_t)(count.QuadPart % frequency.QuadPart) * 1000000000ull / (uint64_t)frequency.QuadPart;
#else
    struct timespec now;

    clock_gettime(CLOCK_MONOTONIC, &now);
    return (uint64_t)now.tv_sec * 1000000000ull + (uint64_t)now.tv_nsec;
#endif
}

}  // namespace
