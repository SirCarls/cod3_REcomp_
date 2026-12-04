/* Big Red One: screenshots of the game's picture.
 *
 * [waw-decomp/bro1] 2026-11-25, for the F2 window's Screenshots row (the menus thread), after Call of Duty 3's
 * scheme (recomp/src/game/screenshot.cpp; nothing of it is used, only the plan):
 *   - only the game's own picture: the frame ngl_vk drew, read back from its target (ngl_vk_target_pixels), never the
 *     window or anything over it (F2, the console);
 *   - as it is shown: through the same color table the window shows it through (the game's gamma ramp, ngl_present.c
 *     window_gamma; BRO_GAMMA=0: none);
 *   - userdata/logs/screenshots/ in the folder bro.toml was read from (else the program's), made when missing;
 *     shot-YYYYMMDD-HHMMSS.png when asked for (bro_screenshot_request; nglSaveScreenshot), auto-...png every
 *     display.screenshot_every seconds (BRO_SCREENSHOT_EVERY; 0, the default: none); a name already there gets -2,
 *     -3 ...; only the newest 100 auto-*.png are kept, shot-*.png are never removed; a log line a file;
 *   - the request is an atomic flag; the drawing reads the frame back only for a frame with a request and copies it;
 *     the PNG is made and written on a thread of its own, so no frame waits for it at any frame rate. A frame read back
 *     while the writer is still busy with the last one is dropped (logged).
 * No key is bound (Call of Duty 3 binds none either: its console and F2 ask). */
#include "bro_screenshot.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "recomp_types.h"
#include "bro_settings.h"

#define AUTO_KEPT 100

#if defined(BRO_HAVE_SDL3)
#include <SDL3/SDL.h>

enum { NONE, ASKED, AUTO };

static SDL_AtomicInt requested;         /* NONE, ASKED or AUTO: the next drawn frame's */
static SDL_Mutex *lock;
static SDL_Condition *wake;
static SDL_Thread *writer;
static struct {                         /* the frame handed to the writer (under lock) */
    int kind;                           /* NONE: the slot is free */
    uint8_t *pixels;                    /* RGBA */
    uint32_t width, height;
    uint8_t ramp[3][256];
    int ramped;
} job;
static int frame_kind;                  /* the drawing's: what this frame is read back for */
static Uint64 last_auto;
static double every = -1.0;
static char folder[4096];

void bro_screenshot_request(void)
{
    SDL_SetAtomicInt(&requested, ASKED);
}

void bro_ngl_save_screenshot(void)
{
    bro_screenshot_request();
    g_eax = 0;
    g_esp += 4u;                        /* ret: the caller pops its one argument */
}

static void find_folder(void)
{
    const char *settings = bro_settings_path();
    char base[4096];
    const char *parts[] = { "userdata", "userdata/logs", "userdata/logs/screenshots" };

    base[0] = '\0';
    if (settings && *settings) {
        const char *slash = strrchr(settings, '/'), *back = strrchr(settings, '\\');

        if (back && (!slash || back > slash))
            slash = back;
        if (slash && (size_t)(slash - settings) + 2 < sizeof base) {
            memcpy(base, settings, (size_t)(slash - settings) + 1);
            base[slash - settings + 1] = '\0';
        }
    }
    if (!base[0]) {
        const char *program = SDL_GetBasePath();

        snprintf(base, sizeof base, "%s", program ? program : "");
    }
    for (size_t i = 0; i < sizeof parts / sizeof parts[0]; i++) {
        snprintf(folder, sizeof folder, "%s%s", base, parts[i]);
        SDL_CreateDirectory(folder);
    }
}

/* <folder>/<prefix>-YYYYMMDD-HHMMSS[-n].png, a name not taken yet. */
static void file_name(const char *prefix, char *out, size_t size)
{
    char stamp[32];
    time_t now = time(NULL);
    struct tm when;
    SDL_PathInfo info;

#if defined(_WIN32)
    localtime_s(&when, &now);
#else
    localtime_r(&now, &when);
#endif
    strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", &when);
    for (int n = 1; n < 1000; n++) {
        if (n == 1)
            snprintf(out, size, "%s/%s-%s.png", folder, prefix, stamp);
        else
            snprintf(out, size, "%s/%s-%s-%d.png", folder, prefix, stamp, n);
        if (!SDL_GetPathInfo(out, &info))
            return;
    }
}

static int by_name(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

/* The oldest auto-*.png beyond AUTO_KEPT removed (the names sort by time); nothing else. */
static void keep_newest_autos(void)
{
    int count = 0;
    char **names = SDL_GlobDirectory(folder, "auto-*.png", 0, &count);

    if (!names)
        return;
    if (count > AUTO_KEPT) {
        char path[4400];

        qsort(names, (size_t)count, sizeof *names, by_name);
        for (int i = 0; i + AUTO_KEPT < count; i++) {
            snprintf(path, sizeof path, "%s/%s", folder, names[i]);
            if (SDL_RemovePath(path))
                fprintf(stderr, "[shot] removed %s (only the newest %d auto- screenshots are kept)\n", path,
                        AUTO_KEPT);
        }
    }
    SDL_free(names);
}

static void write_png(int kind, const uint8_t *pixels, uint32_t width, uint32_t height, const uint8_t (*ramp)[256])
{
    char path[4400], part[4420];
    uint8_t *rgb = (uint8_t *)malloc((size_t)width * height * 3u);
    SDL_Surface *surface;
    SDL_PathInfo info;

    if (!rgb)
        return;
    for (size_t i = 0; i < (size_t)width * height; i++)
        for (int c = 0; c < 3; c++)
            rgb[i * 3 + c] = ramp ? ramp[c][pixels[i * 4 + c]] : pixels[i * 4 + c];
    surface = SDL_CreateSurfaceFrom((int)width, (int)height, SDL_PIXELFORMAT_RGB24, rgb, (int)width * 3);
    file_name(kind == AUTO ? "auto" : "shot", path, sizeof path);
    snprintf(part, sizeof part, "%s.part", path);
    if (!surface || !SDL_SavePNG(surface, part) || !SDL_RenamePath(part, path)) {
        fprintf(stderr, "[shot] can't write %s: %s\n", path, SDL_GetError());
        SDL_RemovePath(part);
    } else if (SDL_GetPathInfo(path, &info)) {
        fprintf(stderr, "[shot] screenshot %s (%ux%u, %lld bytes)\n", path, width, height, (long long)info.size);
    }
    if (surface)
        SDL_DestroySurface(surface);
    free(rgb);
    if (kind == AUTO)
        keep_newest_autos();
}

static int SDLCALL writer_thread(void *unused)
{
    (void)unused;
    for (;;) {
        int kind, ramped;
        uint8_t *pixels;
        uint32_t width, height;
        uint8_t ramp[3][256];

        SDL_LockMutex(lock);
        while (job.kind == NONE)
            SDL_WaitCondition(wake, lock);
        kind = job.kind;
        pixels = job.pixels;
        width = job.width;
        height = job.height;
        ramped = job.ramped;
        memcpy(ramp, job.ramp, sizeof ramp);
        SDL_UnlockMutex(lock);

        write_png(kind, pixels, width, height, ramped ? (const uint8_t (*)[256])ramp : NULL);

        SDL_LockMutex(lock);
        free(job.pixels);
        job.pixels = NULL;
        job.kind = NONE;
        SDL_UnlockMutex(lock);
    }
    return 0;
}

int bro_screenshot_frame_wanted(void)
{
    if (every < 0.0) {
        every = bro_setting_number("display.screenshot_every", "BRO_SCREENSHOT_EVERY", 0.0);
        if (every < 0.0)
            every = 0.0;
        last_auto = SDL_GetTicks();
        if (every > 0.0)
            fprintf(stderr, "[shot] a screenshot every %g s (display.screenshot_every)\n", every);
    }
    {   /* BRO_SCREENSHOT_TEST=<s>: one asked-for screenshot that many seconds after the first frame (for test runs) */
        static Uint64 test_at = (Uint64)-1;

        if (test_at == (Uint64)-1) {
            const char *t = getenv("BRO_SCREENSHOT_TEST");

            test_at = t && *t ? SDL_GetTicks() + (Uint64)(atof(t) * 1000.0) : 0;
        }
        if (test_at && SDL_GetTicks() >= test_at) {
            test_at = 0;
            bro_screenshot_request();
        }
    }
    if (every > 0.0 && (double)(SDL_GetTicks() - last_auto) >= every * 1000.0) {
        last_auto = SDL_GetTicks();
        SDL_CompareAndSwapAtomicInt(&requested, NONE, AUTO);
    }
    frame_kind = SDL_SetAtomicInt(&requested, NONE);
    return frame_kind != NONE;
}

int bro_screenshot_this_frame(void)
{
    return frame_kind != NONE;
}

void bro_screenshot_frame_drawn(const uint8_t *pixels, uint32_t width, uint32_t height, const uint8_t (*ramp)[256])
{
    const int kind = frame_kind;
    uint8_t *copy;

    frame_kind = NONE;
    if (kind == NONE || !pixels || !width || !height)
        return;
    if (!writer) {
        lock = SDL_CreateMutex();
        wake = SDL_CreateCondition();
        find_folder();
        writer = lock && wake ? SDL_CreateThread(writer_thread, "bro screenshots", NULL) : NULL;
        if (!writer) {
            fprintf(stderr, "[shot] no writer thread: %s\n", SDL_GetError());
            return;
        }
    }
    SDL_LockMutex(lock);
    if (job.kind != NONE) {
        SDL_UnlockMutex(lock);
        fprintf(stderr, "[shot] a screenshot is still being written; this frame's is left out\n");
        return;
    }
    SDL_UnlockMutex(lock);
    copy = (uint8_t *)malloc((size_t)width * height * 4u);  /* the drawing's one cost: this copy */
    if (!copy)
        return;
    memcpy(copy, pixels, (size_t)width * height * 4u);
    SDL_LockMutex(lock);
    job.pixels = copy;
    job.width = width;
    job.height = height;
    job.ramped = ramp != NULL;
    if (ramp)
        memcpy(job.ramp, ramp, sizeof job.ramp);
    job.kind = kind;
    SDL_SignalCondition(wake);
    SDL_UnlockMutex(lock);
}

#else   /* no SDL3: no screenshots */

void bro_screenshot_request(void) {}
int bro_screenshot_frame_wanted(void) { return 0; }
int bro_screenshot_this_frame(void) { return 0; }
void bro_screenshot_frame_drawn(const uint8_t *pixels, uint32_t width, uint32_t height, const uint8_t (*ramp)[256])
{
    (void)pixels; (void)width; (void)height; (void)ramp;
}
void bro_ngl_save_screenshot(void) { g_eax = 0; g_esp += 4u; }

#endif
