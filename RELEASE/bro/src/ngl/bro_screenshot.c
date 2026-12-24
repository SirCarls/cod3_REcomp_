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
 *   - the writer is shared (bro_writer_submit): a queue of BRO_WRITER_SLOTS jobs, the [waw-decomp/bro1] 2026-12-07
 *     test dumps' pictures (ngl_present.c save_target) too; a frame finding it full [waw-decomp/bro1] 2026-12-07
 *     is dropped (logged), an asked screenshot carried as before. The PNG is made in [waw-decomp/bro1] 2026-12-07
 *     memory and written through <name>.part, renamed over <name> in one step. At [waw-decomp/bro1] 2026-12-07
 *     exit (atexit) the queue gets BRO_WRITER_DRAIN_MS (2000) to finish, the thread [waw-decomp/bro1] 2026-12-07
 *     is stopped and joined, and the .part of a job stopped half way is removed. [waw-decomp/bro1] 2026-12-07
 * No key is bound (Call of Duty 3 binds none either: its console and F2 ask). */
#include "bro_screenshot.h"

#include <errno.h>                                                                   /* [waw-decomp/bro1] 2026-12-07 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "recomp_types.h"
#include "bro_settings.h"
#include "bro_viewstate.h"          /* [waw-decomp/bro1] 2026-12-01 P9 (BRO_VIEWSTATE_CHECK=1) */
#include "bro_path.h"               /* the .part's one-step rename, UTF-8 paths [waw-decomp/bro1] 2026-12-07 */

#define AUTO_KEPT 100
/* a file is written in pieces this big, a stop checked between them [waw-decomp/bro1] 2026-12-07 */
#define WRITE_PIECE (256u * 1024u)                                                   /* [waw-decomp/bro1] 2026-12-07 */
#define DRAIN_MS 2000               /* at exit: the queue's time to finish [waw-decomp/bro1] 2026-12-07 */
#define STOP_MS 500                 /* then: the running job's to stop [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
static void writer_part(const char *path);                                           /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
const char *bro_writer_write_file(const char *path, const void *data, size_t size,   /* [waw-decomp/bro1] 2026-12-07 */
                                  int durable)                                       /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    static _Thread_local char why[256];                                              /* [waw-decomp/bro1] 2026-12-07 */
    char part[4600];                                                                 /* [waw-decomp/bro1] 2026-12-07 */
    const char *failed = NULL;                                                       /* [waw-decomp/bro1] 2026-12-07 */
    size_t at = 0;                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    FILE *out;                                                                       /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    snprintf(part, sizeof part, "%s.part", path);                                    /* [waw-decomp/bro1] 2026-12-07 */
    if (!(out = bro_fopen_utf8(part, "wb"))) {                                       /* [waw-decomp/bro1] 2026-12-07 */
        snprintf(why, sizeof why, "%s", bro_path_error());                           /* [waw-decomp/bro1] 2026-12-07 */
        return why;                                                                  /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                                /* [waw-decomp/bro1] 2026-12-07 */
    writer_part(part);              /* removed at exit if the job is cut off [waw-decomp/bro1] 2026-12-07 */
    while (at < size && !failed) {                                                   /* [waw-decomp/bro1] 2026-12-07 */
        const size_t n = size - at > WRITE_PIECE ? WRITE_PIECE : size - at;          /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
        if (bro_writer_stopping())                                                   /* [waw-decomp/bro1] 2026-12-07 */
            failed = "stopped: the game is ending";                                  /* [waw-decomp/bro1] 2026-12-07 */
        else if (fwrite((const char *)data + at, 1, n, out) != n)                    /* [waw-decomp/bro1] 2026-12-07 */
            failed = strerror(errno);                                                /* [waw-decomp/bro1] 2026-12-07 */
        at += n;                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                                /* [waw-decomp/bro1] 2026-12-07 */
    if (!failed && durable && bro_file_sync(out) != 0)                               /* [waw-decomp/bro1] 2026-12-07 */
        failed = bro_path_error();                                                   /* [waw-decomp/bro1] 2026-12-07 */
    if (fclose(out) != 0 && !failed)                                                 /* [waw-decomp/bro1] 2026-12-07 */
        failed = strerror(errno);                                                    /* [waw-decomp/bro1] 2026-12-07 */
    if (!failed && bro_rename_replace(part, path) != 0)                              /* [waw-decomp/bro1] 2026-12-07 */
        failed = bro_path_error();                                                   /* [waw-decomp/bro1] 2026-12-07 */
    if (failed) {                                                                    /* [waw-decomp/bro1] 2026-12-07 */
        snprintf(why, sizeof why, "%s", failed);                                     /* [waw-decomp/bro1] 2026-12-07 */
        bro_remove_utf8(part);      /* never a .part left; the old file kept [waw-decomp/bro1] 2026-12-07 */
    }                                                                                /* [waw-decomp/bro1] 2026-12-07 */
    writer_part(NULL);                                                               /* [waw-decomp/bro1] 2026-12-07 */
    return failed ? why : NULL;                                                      /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                    /* [waw-decomp/bro1] 2026-12-07 */

#if defined(BRO_HAVE_SDL3)
#include <SDL3/SDL.h>

enum { NONE, ASKED, AUTO };

static SDL_AtomicInt requested;         /* NONE, ASKED or AUTO: the next drawn frame's */
static SDL_Mutex *lock;
static SDL_Condition *wake;
static SDL_Condition *idle;             /* a job done, or the thread ended [waw-decomp/bro1] 2026-12-07 */
static SDL_Thread *writer;
static SDL_ThreadID writer_id;                                                       /* [waw-decomp/bro1] 2026-12-07 */
static int writer_failed;               /* it couldn't start: callers write [waw-decomp/bro1] 2026-12-07 */
static struct {                         /* the queue (under lock): a ring [waw-decomp/bro1] 2026-12-07 */
    bro_writer_job run;                                                              /* [waw-decomp/bro1] 2026-12-07 */
    void *job;                                                                       /* [waw-decomp/bro1] 2026-12-07 */
} queue[BRO_WRITER_SLOTS];                                                           /* [waw-decomp/bro1] 2026-12-07 */
static int queue_head, queue_count;                                                  /* [waw-decomp/bro1] 2026-12-07 */
static int busy;                        /* a job is running [waw-decomp/bro1] 2026-12-07 */
static int closed;                      /* bro_writer_shutdown began: no new jobs [waw-decomp/bro1] 2026-12-07 */
static int exited;                      /* the thread has ended [waw-decomp/bro1] 2026-12-07 */
static SDL_AtomicInt stopping;          /* the running job is to stop [waw-decomp/bro1] 2026-12-07 */
static char part_path[4600];            /* the running job's .part, "" for none [waw-decomp/bro1] 2026-12-07 */
struct shot {                           /* a screenshot: the frame, pixels after [waw-decomp/bro1] 2026-12-07 */
    int kind;                                                                        /* [waw-decomp/bro1] 2026-12-07 */
    uint32_t width, height;
    int ramped;                                                                      /* [waw-decomp/bro1] 2026-12-07 */
    uint8_t ramp[3][256];
};                                                                                   /* [waw-decomp/bro1] 2026-12-07 */
static int frame_kind;                  /* the drawing's: what this frame is read back for */
/* [waw-decomp/bro1] 2026-12-01 P9 cross-frame: a request is taken by the frame that is about to be drawn (frame_kind).
 * When that frame's draw failed (ngl_present_frame returns before bro_screenshot_frame_drawn) the next frame's
 * bro_screenshot_frame_wanted overwrote frame_kind with "none": the asked screenshot was lost; and an asked one that
 * found the writer busy (an automatic one still being written) was dropped. Both are carried to the next frame now.
 * BRO_SHOT_CARRY=0: as before. */
static int carry = -1;
static unsigned long kind_frame;        /* the frame that took frame_kind */
static struct bro_viewstate_slot vs_shot = { .name = "screenshot request (bro_screenshot.c)" };

static int carry_on(void)
{
    if (carry < 0) {
        const char *v = getenv("BRO_SHOT_CARRY");

        carry = !(v && v[0] == '0');
    }
    return carry;
}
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
    char path[4400];                                                                 /* [waw-decomp/bro1] 2026-12-07 */
    uint8_t *rgb = (uint8_t *)malloc((size_t)width * height * 3u);
    SDL_Surface *surface;
    SDL_IOStream *memory;                                                            /* [waw-decomp/bro1] 2026-12-07 */
    const void *png = NULL;                                                          /* [waw-decomp/bro1] 2026-12-07 */
    Sint64 size = 0;                                                                 /* [waw-decomp/bro1] 2026-12-07 */
    const char *why = NULL;                                                          /* [waw-decomp/bro1] 2026-12-07 */

    if (!rgb)
        return;
    for (size_t i = 0; i < (size_t)width * height; i++)
        for (int c = 0; c < 3; c++)
            rgb[i * 3 + c] = ramp ? ramp[c][pixels[i * 4 + c]] : pixels[i * 4 + c];
    surface = SDL_CreateSurfaceFrom((int)width, (int)height, SDL_PIXELFORMAT_RGB24, rgb, (int)width * 3);
    file_name(kind == AUTO ? "auto" : "shot", path, sizeof path);
    /* The PNG is made in memory, then written through <name>.part (in [waw-decomp/bro1] 2026-12-07
     * pieces, so a stop at exit is seen within one), renamed over <name> [waw-decomp/bro1] 2026-12-07
     * in one step. SDL_SavePNG wrote the .part in one long call that the [waw-decomp/bro1] 2026-12-07
     * exit could cut short, leaving the .part behind. */                            /* [waw-decomp/bro1] 2026-12-07 */
    memory = SDL_IOFromDynamicMem();                                                 /* [waw-decomp/bro1] 2026-12-07 */
    if (!surface || !memory || !SDL_SavePNG_IO(surface, memory, false)) {            /* [waw-decomp/bro1] 2026-12-07 */
        why = SDL_GetError();                                                        /* [waw-decomp/bro1] 2026-12-07 */
    } else {                                                                         /* [waw-decomp/bro1] 2026-12-07 */
        png = SDL_GetPointerProperty(SDL_GetIOProperties(memory),                    /* [waw-decomp/bro1] 2026-12-07 */
                                     SDL_PROP_IOSTREAM_DYNAMIC_MEMORY_POINTER, NULL); /* [waw-decomp/bro1] 2026-12-07 */
        size = SDL_TellIO(memory);                                                   /* [waw-decomp/bro1] 2026-12-07 */
        why = png && size > 0 ? bro_writer_write_file(path, png, (size_t)size, 0)    /* [waw-decomp/bro1] 2026-12-07 */
                              : "no PNG was made";                                   /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                                /* [waw-decomp/bro1] 2026-12-07 */
    if (why)                                                                         /* [waw-decomp/bro1] 2026-12-07 */
        fprintf(stderr, "[shot] can't write %s: %s\n", path, why);                   /* [waw-decomp/bro1] 2026-12-07 */
    else                                                                             /* [waw-decomp/bro1] 2026-12-07 */
        fprintf(stderr, "[shot] screenshot %s (%ux%u, %lld bytes)\n", path,          /* [waw-decomp/bro1] 2026-12-07 */
                width, height, (long long)size);                                     /* [waw-decomp/bro1] 2026-12-07 */
    if (memory)                                                                      /* [waw-decomp/bro1] 2026-12-07 */
        SDL_CloseIO(memory);                                                         /* [waw-decomp/bro1] 2026-12-07 */
    if (surface)
        SDL_DestroySurface(surface);
    free(rgb);
    if (kind == AUTO && !why)                                                        /* [waw-decomp/bro1] 2026-12-07 */
        keep_newest_autos();
}                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
static void shot_run(void *job, int discard)    /* a bro_writer_job [waw-decomp/bro1] 2026-12-07 */
{                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    struct shot *s = (struct shot *)job;                                             /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    if (!discard)                                                                    /* [waw-decomp/bro1] 2026-12-07 */
        write_png(s->kind, (const uint8_t *)(s + 1), s->width, s->height,            /* [waw-decomp/bro1] 2026-12-07 */
                  s->ramped ? (const uint8_t (*)[256])s->ramp : NULL);               /* [waw-decomp/bro1] 2026-12-07 */
    free(s);                                                                         /* [waw-decomp/bro1] 2026-12-07 */
}

static int SDLCALL writer_thread(void *unused)
{
    bro_writer_job run;                                                              /* [waw-decomp/bro1] 2026-12-07 */
    void *job;                                                                       /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    (void)unused;
    SDL_LockMutex(lock);                                                             /* [waw-decomp/bro1] 2026-12-07 */
    for (;;) {
        while (!queue_count && !SDL_GetAtomicInt(&stopping))                         /* [waw-decomp/bro1] 2026-12-07 */
            SDL_WaitCondition(wake, lock);                                           /* [waw-decomp/bro1] 2026-12-07 */
        if (SDL_GetAtomicInt(&stopping))                                             /* [waw-decomp/bro1] 2026-12-07 */
            break;                                                                   /* [waw-decomp/bro1] 2026-12-07 */
        run = queue[queue_head].run;                                                 /* [waw-decomp/bro1] 2026-12-07 */
        job = queue[queue_head].job;                                                 /* [waw-decomp/bro1] 2026-12-07 */
        queue_head = (queue_head + 1) % BRO_WRITER_SLOTS;                            /* [waw-decomp/bro1] 2026-12-07 */
        queue_count--;                                                               /* [waw-decomp/bro1] 2026-12-07 */
        busy = 1;                                                                    /* [waw-decomp/bro1] 2026-12-07 */
        SDL_UnlockMutex(lock);                                                       /* [waw-decomp/bro1] 2026-12-07 */
        run(job, 0);                                                                 /* [waw-decomp/bro1] 2026-12-07 */
        SDL_LockMutex(lock);                                                         /* [waw-decomp/bro1] 2026-12-07 */
        busy = 0;                                                                    /* [waw-decomp/bro1] 2026-12-07 */
        SDL_BroadcastCondition(idle);                                                /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                                /* [waw-decomp/bro1] 2026-12-07 */
    while (queue_count) {               /* stopped: the rest freed, not written [waw-decomp/bro1] 2026-12-07 */
        run = queue[queue_head].run;                                                 /* [waw-decomp/bro1] 2026-12-07 */
        job = queue[queue_head].job;                                                 /* [waw-decomp/bro1] 2026-12-07 */
        queue_head = (queue_head + 1) % BRO_WRITER_SLOTS;                            /* [waw-decomp/bro1] 2026-12-07 */
        queue_count--;                                                               /* [waw-decomp/bro1] 2026-12-07 */
        SDL_UnlockMutex(lock);                                                       /* [waw-decomp/bro1] 2026-12-07 */
        run(job, 1);                                                                 /* [waw-decomp/bro1] 2026-12-07 */
        SDL_LockMutex(lock);                                                         /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                                /* [waw-decomp/bro1] 2026-12-07 */
    exited = 1;                                                                      /* [waw-decomp/bro1] 2026-12-07 */
    SDL_BroadcastCondition(idle);                                                    /* [waw-decomp/bro1] 2026-12-07 */
    SDL_UnlockMutex(lock);                                                           /* [waw-decomp/bro1] 2026-12-07 */
    return 0;                                                                        /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
/* The .part the writer thread's job is writing (NULL: done with it). Only [waw-decomp/bro1] 2026-12-07
 * the writer thread's own are kept: a synchronous dump on the drawing's [waw-decomp/bro1] 2026-12-07
 * thread removes its own .part itself. */                                           /* [waw-decomp/bro1] 2026-12-07 */
static void writer_part(const char *path)                                            /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    if (!writer || SDL_GetCurrentThreadID() != writer_id)                            /* [waw-decomp/bro1] 2026-12-07 */
        return;                                                                      /* [waw-decomp/bro1] 2026-12-07 */
    SDL_LockMutex(lock);                                                             /* [waw-decomp/bro1] 2026-12-07 */
    snprintf(part_path, sizeof part_path, "%s", path ? path : "");                   /* [waw-decomp/bro1] 2026-12-07 */
    SDL_UnlockMutex(lock);                                                           /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
int bro_writer_stopping(void)                                                        /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    return SDL_GetAtomicInt(&stopping);                                              /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
/* The thread, made by the first job (the drawing's thread). [waw-decomp/bro1] 2026-12-07 */
static int writer_start(void)                                                        /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    if (writer)                                                                      /* [waw-decomp/bro1] 2026-12-07 */
        return 1;                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    if (writer_failed)                                                               /* [waw-decomp/bro1] 2026-12-07 */
        return 0;                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    lock = SDL_CreateMutex();                                                        /* [waw-decomp/bro1] 2026-12-07 */
    wake = SDL_CreateCondition();                                                    /* [waw-decomp/bro1] 2026-12-07 */
    idle = SDL_CreateCondition();                                                    /* [waw-decomp/bro1] 2026-12-07 */
    if (lock && wake && idle)                                                        /* [waw-decomp/bro1] 2026-12-07 */
        writer = SDL_CreateThread(writer_thread, "bro writer", NULL);                /* [waw-decomp/bro1] 2026-12-07 */
    if (!writer) {                                                                   /* [waw-decomp/bro1] 2026-12-07 */
        writer_failed = 1;                                                           /* [waw-decomp/bro1] 2026-12-07 */
        fprintf(stderr, "[shot] no writer thread (%s): files are written in the "    /* [waw-decomp/bro1] 2026-12-07 */
                "frame\n", SDL_GetError());                                          /* [waw-decomp/bro1] 2026-12-07 */
        return 0;                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                                /* [waw-decomp/bro1] 2026-12-07 */
    writer_id = SDL_GetThreadID(writer);                                             /* [waw-decomp/bro1] 2026-12-07 */
    /* every way out runs exit(): check_quit, the reboot, the game's end [waw-decomp/bro1] 2026-12-07 */
    atexit(bro_writer_shutdown);                                                     /* [waw-decomp/bro1] 2026-12-07 */
    return 1;                                                                        /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
int bro_writer_submit(bro_writer_job run, void *job)                                 /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    int queued = 0;                                                                  /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    if (!writer_start())                                                             /* [waw-decomp/bro1] 2026-12-07 */
        return -1;                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    SDL_LockMutex(lock);                                                             /* [waw-decomp/bro1] 2026-12-07 */
    if (!closed && queue_count < BRO_WRITER_SLOTS) {                                 /* [waw-decomp/bro1] 2026-12-07 */
        queue[(queue_head + queue_count) % BRO_WRITER_SLOTS].run = run;              /* [waw-decomp/bro1] 2026-12-07 */
        queue[(queue_head + queue_count) % BRO_WRITER_SLOTS].job = job;              /* [waw-decomp/bro1] 2026-12-07 */
        queue_count++;                                                               /* [waw-decomp/bro1] 2026-12-07 */
        queued = 1;                                                                  /* [waw-decomp/bro1] 2026-12-07 */
        SDL_SignalCondition(wake);                                                   /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                                /* [waw-decomp/bro1] 2026-12-07 */
    SDL_UnlockMutex(lock);                                                           /* [waw-decomp/bro1] 2026-12-07 */
    return queued;                                                                   /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
int bro_writer_room(void)                                                            /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    int room;                                                                        /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    if (!writer)                        /* not yet, or none (the caller writes) [waw-decomp/bro1] 2026-12-07 */
        return closed ? 0 : BRO_WRITER_SLOTS;                                        /* [waw-decomp/bro1] 2026-12-07 */
    SDL_LockMutex(lock);                                                             /* [waw-decomp/bro1] 2026-12-07 */
    room = closed ? 0 : BRO_WRITER_SLOTS - queue_count;                              /* [waw-decomp/bro1] 2026-12-07 */
    SDL_UnlockMutex(lock);                                                           /* [waw-decomp/bro1] 2026-12-07 */
    return room;                                                                     /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
/* Waits on idle until done() or until (SDL ticks); 1 if done() came. [waw-decomp/bro1] 2026-12-07 */
static int wait_until(int (*done)(void), Uint64 until)                               /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    while (!done()) {                                                                /* [waw-decomp/bro1] 2026-12-07 */
        const Uint64 now = SDL_GetTicks();                                           /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
        if (now >= until)                                                            /* [waw-decomp/bro1] 2026-12-07 */
            return 0;                                                                /* [waw-decomp/bro1] 2026-12-07 */
        SDL_WaitConditionTimeout(idle, lock, (Sint32)(until - now));                 /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                                /* [waw-decomp/bro1] 2026-12-07 */
    return 1;                                                                        /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
static int drained(void)                                                             /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    return !queue_count && !busy;                                                    /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
static int ended(void)                                                               /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    return exited;                                                                   /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
void bro_writer_shutdown(void)                                                       /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    const char *v = getenv("BRO_WRITER_DRAIN_MS");                                   /* [waw-decomp/bro1] 2026-12-07 */
    const Uint64 drain = v && *v ? (Uint64)strtoul(v, NULL, 10) : DRAIN_MS;          /* [waw-decomp/bro1] 2026-12-07 */
    int left, done;                                                                  /* [waw-decomp/bro1] 2026-12-07 */
    char part[4600];                                                                 /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    if (!writer || closed)                                                           /* [waw-decomp/bro1] 2026-12-07 */
        return;                                                                      /* [waw-decomp/bro1] 2026-12-07 */
    SDL_LockMutex(lock);                                                             /* [waw-decomp/bro1] 2026-12-07 */
    closed = 1;                         /* no new jobs from here [waw-decomp/bro1] 2026-12-07 */
    done = wait_until(drained, SDL_GetTicks() + drain);                              /* [waw-decomp/bro1] 2026-12-07 */
    left = queue_count + busy;                                                       /* [waw-decomp/bro1] 2026-12-07 */
    SDL_SetAtomicInt(&stopping, 1);     /* the job stops at its next piece [waw-decomp/bro1] 2026-12-07 */
    SDL_BroadcastCondition(wake);                                                    /* [waw-decomp/bro1] 2026-12-07 */
    done = wait_until(ended, SDL_GetTicks() + STOP_MS);                              /* [waw-decomp/bro1] 2026-12-07 */
    snprintf(part, sizeof part, "%s", part_path);                                    /* [waw-decomp/bro1] 2026-12-07 */
    SDL_UnlockMutex(lock);                                                           /* [waw-decomp/bro1] 2026-12-07 */
    if (done) {                                                                      /* [waw-decomp/bro1] 2026-12-07 */
        SDL_WaitThread(writer, NULL);                                                /* [waw-decomp/bro1] 2026-12-07 */
    } else {                            /* stuck in a write: the process ends it [waw-decomp/bro1] 2026-12-07 */
        SDL_DetachThread(writer);                                                    /* [waw-decomp/bro1] 2026-12-07 */
        fprintf(stderr, "[shot] at exit: the writer didn't stop in %d ms; not "      /* [waw-decomp/bro1] 2026-12-07 */
                "waited for\n", STOP_MS);                                            /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                                /* [waw-decomp/bro1] 2026-12-07 */
    writer = NULL;                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    if (part[0]) {                      /* only the .part the stuck job was writing [waw-decomp/bro1] 2026-12-07 */
        if (bro_remove_utf8(part) == 0)                                              /* [waw-decomp/bro1] 2026-12-07 */
            fprintf(stderr, "[shot] at exit: removed %s, left half written\n", part); /* [waw-decomp/bro1] 2026-12-07 */
        else                                                                         /* [waw-decomp/bro1] 2026-12-07 */
            fprintf(stderr, "[shot] at exit: can't remove %s (%s)\n", part,          /* [waw-decomp/bro1] 2026-12-07 */
                    bro_path_error());                                               /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                                /* [waw-decomp/bro1] 2026-12-07 */
    if (left)                                                                        /* [waw-decomp/bro1] 2026-12-07 */
        fprintf(stderr, "[shot] at exit: %d file(s) not written in %llu ms; "        /* [waw-decomp/bro1] 2026-12-07 */
                "left out\n", left, (unsigned long long)drain);                      /* [waw-decomp/bro1] 2026-12-07 */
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
    {
        int kind = SDL_SetAtomicInt(&requested, NONE);

        if (frame_kind != NONE) {           /* taken by a frame that was never drawn */
            if (bro_viewstate_on()) {
                char what[160];

                snprintf(what, sizeof what, "a %s screenshot taken by frame %lu, which was never drawn: %s",
                         frame_kind == ASKED ? "asked" : "automatic", kind_frame,
                         carry_on() ? "carried to this frame" : "lost");
                bro_viewstate_mismatch_kind(&vs_shot, BRO_MISMATCH_FRAME, what);
            }
            if (carry_on() && (kind == NONE || frame_kind == ASKED))
                kind = frame_kind;
        }
        frame_kind = kind;
        kind_frame = bro_viewstate_frame;
    }
    return frame_kind != NONE;
}

int bro_screenshot_this_frame(void)
{
    return frame_kind != NONE;
}

void bro_screenshot_frame_drawn(const uint8_t *pixels, uint32_t width, uint32_t height, const uint8_t (*ramp)[256])
{
    const int kind = frame_kind;
    struct shot *job;                                                                /* [waw-decomp/bro1] 2026-12-07 */
    int queued;                                                                      /* [waw-decomp/bro1] 2026-12-07 */

    frame_kind = NONE;
    if (kind == NONE || !pixels || !width || !height)
        return;
    if (!folder[0])                                                                  /* [waw-decomp/bro1] 2026-12-07 */
        find_folder();
    /* A queue with room: the frame copied and handed over. Full (or the [waw-decomp/bro1] 2026-12-07
     * writer stopped): left out, an asked one carried; checked before the [waw-decomp/bro1] 2026-12-07
     * copy, so none is made for nothing. */                                         /* [waw-decomp/bro1] 2026-12-07 */
    if (bro_writer_room() > 0) {                                                     /* [waw-decomp/bro1] 2026-12-07 */
        job = (struct shot *)malloc(sizeof *job + (size_t)width * height * 4u);      /* [waw-decomp/bro1] 2026-12-07 */
        if (!job)                                                                    /* [waw-decomp/bro1] 2026-12-07 */
            return;
        job->kind = kind;               /* the drawing's one cost: this copy [waw-decomp/bro1] 2026-12-07 */
        job->width = width;                                                          /* [waw-decomp/bro1] 2026-12-07 */
        job->height = height;                                                        /* [waw-decomp/bro1] 2026-12-07 */
        job->ramped = ramp != NULL;                                                  /* [waw-decomp/bro1] 2026-12-07 */
        if (ramp)                                                                    /* [waw-decomp/bro1] 2026-12-07 */
            memcpy(job->ramp, ramp, sizeof job->ramp);                               /* [waw-decomp/bro1] 2026-12-07 */
        memcpy(job + 1, pixels, (size_t)width * height * 4u);                        /* [waw-decomp/bro1] 2026-12-07 */
        queued = bro_writer_submit(shot_run, job);                                   /* [waw-decomp/bro1] 2026-12-07 */
        if (queued < 0)                 /* no thread: written here [waw-decomp/bro1] 2026-12-07 */
            shot_run(job, 0);                                                        /* [waw-decomp/bro1] 2026-12-07 */
        if (queued)                                                                  /* [waw-decomp/bro1] 2026-12-07 */
            return;                                                                  /* [waw-decomp/bro1] 2026-12-07 */
        free(job);                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    }
    {                                                                                /* [waw-decomp/bro1] 2026-12-07 */
        const int again = kind == ASKED && carry_on();

        if (again)      /* [waw-decomp/bro1] 2026-12-01 P9: the asked one goes to the next frame */
            SDL_CompareAndSwapAtomicInt(&requested, NONE, ASKED);
        if (bro_viewstate_on()) {
            char what[160];

            snprintf(what, sizeof what, "the %s screenshot of frame %lu found the writer busy: %s",
                     kind == ASKED ? "asked" : "automatic", kind_frame, again ? "carried to the next frame" : "lost");
            bro_viewstate_mismatch_kind(&vs_shot, BRO_MISMATCH_FRAME, what);
        }
        if (!again)     /* carried: no line each frame while the writer works */
            fprintf(stderr, "[shot] the writer's queue is full; this frame's "       /* [waw-decomp/bro1] 2026-12-07 */
                    "screenshot is left out\n");                                     /* [waw-decomp/bro1] 2026-12-07 */
    }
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
static void writer_part(const char *path) { (void)path; }                            /* [waw-decomp/bro1] 2026-12-07 */
int bro_writer_submit(bro_writer_job run, void *job)                                 /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    (void)run;                                                                       /* [waw-decomp/bro1] 2026-12-07 */
    (void)job;                                                                       /* [waw-decomp/bro1] 2026-12-07 */
    return -1;                          /* no thread: the caller writes [waw-decomp/bro1] 2026-12-07 */
}                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
int bro_writer_room(void) { return BRO_WRITER_SLOTS; }                               /* [waw-decomp/bro1] 2026-12-07 */
int bro_writer_stopping(void) { return 0; }                                          /* [waw-decomp/bro1] 2026-12-07 */
void bro_writer_shutdown(void) {}                                                    /* [waw-decomp/bro1] 2026-12-07 */

#endif
