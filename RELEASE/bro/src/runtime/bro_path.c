/* Big Red One: file names as UTF-8 on every system (bro_path.h). [waw-decomp/bro1] 2026-12-07
 * [waw-decomp/bro1] 2026-12-07
 * Windows: each path is made UTF-16 (MultiByteToWideChar, CP_UTF8, bad [waw-decomp/bro1] 2026-12-07
 * bytes refused) and the wide call made; names read back are made UTF-8. [waw-decomp/bro1] 2026-12-07
 * Linux: the plain calls, which take any bytes. */                                  /* [waw-decomp/bro1] 2026-12-07 */
#include "bro_path.h"                                                                /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
#include <errno.h>                                                                   /* [waw-decomp/bro1] 2026-12-07 */
#include <stdlib.h>                                                                  /* [waw-decomp/bro1] 2026-12-07 */
#include <string.h>                                                                  /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
#if defined(_WIN32)                                                                  /* [waw-decomp/bro1] 2026-12-07 */
#include <windows.h>                                                                 /* [waw-decomp/bro1] 2026-12-07 */
#include <io.h>                                                                      /* [waw-decomp/bro1] 2026-12-07 */
#else                                                                                /* [waw-decomp/bro1] 2026-12-07 */
#include <dirent.h>                                                                  /* [waw-decomp/bro1] 2026-12-07 */
#include <fcntl.h>                                                                   /* [waw-decomp/bro1] 2026-12-07 */
#include <fnmatch.h>                                                                 /* [waw-decomp/bro1] 2026-12-07 */
#include <unistd.h>                                                                  /* [waw-decomp/bro1] 2026-12-07 */
#endif                                                                               /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
static _Thread_local char last_error[192];                                           /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
const char *bro_path_error(void)                                                     /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    return last_error[0] ? last_error : "no error";                                  /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
#if defined(_WIN32)                                                                  /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
static void note_windows_error(DWORD code)                                           /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    char text[160];                                                                  /* [waw-decomp/bro1] 2026-12-07 */
    DWORD n = FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM                              /* [waw-decomp/bro1] 2026-12-07 */
                             | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, code, 0,         /* [waw-decomp/bro1] 2026-12-07 */
                             text, (DWORD)sizeof text, NULL);                        /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    while (n && (text[n - 1] == '\r' || text[n - 1] == '\n' || text[n - 1] == '.'))  /* [waw-decomp/bro1] 2026-12-07 */
        text[--n] = '\0';                                                            /* [waw-decomp/bro1] 2026-12-07 */
    snprintf(last_error, sizeof last_error, "%s (Windows error %lu)",                /* [waw-decomp/bro1] 2026-12-07 */
             n ? text : "unknown", (unsigned long)code);                             /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
/* UTF-8 to a new UTF-16 string (free it); NULL for bytes that aren't UTF-8. [waw-decomp/bro1] 2026-12-07 */
static wchar_t *widen(const char *text)                                              /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, NULL, 0);   /* [waw-decomp/bro1] 2026-12-07 */
    wchar_t *wide;                                                                   /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    if (n <= 0) {                                                                    /* [waw-decomp/bro1] 2026-12-07 */
        note_windows_error(GetLastError());                                          /* [waw-decomp/bro1] 2026-12-07 */
        return NULL;                                                                 /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                                /* [waw-decomp/bro1] 2026-12-07 */
    if (!(wide = (wchar_t *)malloc((size_t)n * sizeof *wide))) {                     /* [waw-decomp/bro1] 2026-12-07 */
        snprintf(last_error, sizeof last_error, "out of memory");                    /* [waw-decomp/bro1] 2026-12-07 */
        return NULL;                                                                 /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                                /* [waw-decomp/bro1] 2026-12-07 */
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, wide, n);           /* [waw-decomp/bro1] 2026-12-07 */
    return wide;                                                                     /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
/* UTF-16 to a new UTF-8 string (free it). [waw-decomp/bro1] 2026-12-07 */
static char *narrow(const wchar_t *wide)                                             /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    int n = WideCharToMultiByte(CP_UTF8, 0, wide, -1, NULL, 0, NULL, NULL);          /* [waw-decomp/bro1] 2026-12-07 */
    char *text;                                                                      /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    if (n <= 0 || !(text = (char *)malloc((size_t)n)))                               /* [waw-decomp/bro1] 2026-12-07 */
        return NULL;                                                                 /* [waw-decomp/bro1] 2026-12-07 */
    WideCharToMultiByte(CP_UTF8, 0, wide, -1, text, n, NULL, NULL);                  /* [waw-decomp/bro1] 2026-12-07 */
    return text;                                                                     /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
FILE *bro_fopen_utf8(const char *path, const char *mode)                             /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    wchar_t *wpath = widen(path), *wmode = widen(mode);                              /* [waw-decomp/bro1] 2026-12-07 */
    FILE *f = NULL;                                                                  /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    if (wpath && wmode) {                                                            /* [waw-decomp/bro1] 2026-12-07 */
        f = _wfopen(wpath, wmode);                                                   /* [waw-decomp/bro1] 2026-12-07 */
        if (!f)                                                                      /* [waw-decomp/bro1] 2026-12-07 */
            snprintf(last_error, sizeof last_error, "%s", strerror(errno));          /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                                /* [waw-decomp/bro1] 2026-12-07 */
    free(wpath);                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    free(wmode);                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    return f;                                                                        /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
int bro_file_sync(FILE *f)                                                           /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    if (fflush(f) != 0 || _commit(_fileno(f)) != 0) {                                /* [waw-decomp/bro1] 2026-12-07 */
        snprintf(last_error, sizeof last_error, "%s", strerror(errno));              /* [waw-decomp/bro1] 2026-12-07 */
        return -1;                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                                /* [waw-decomp/bro1] 2026-12-07 */
    return 0;                                                                        /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
int bro_rename_replace(const char *from, const char *to)                             /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    wchar_t *wfrom = widen(from), *wto = widen(to);                                  /* [waw-decomp/bro1] 2026-12-07 */
    int result = -1;                                                                 /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    if (wfrom && wto) {                                                              /* [waw-decomp/bro1] 2026-12-07 */
        if (MoveFileExW(wfrom, wto,                                                  /* [waw-decomp/bro1] 2026-12-07 */
                        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))         /* [waw-decomp/bro1] 2026-12-07 */
            result = 0;                                                              /* [waw-decomp/bro1] 2026-12-07 */
        else                                                                         /* [waw-decomp/bro1] 2026-12-07 */
            note_windows_error(GetLastError());                                      /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                                /* [waw-decomp/bro1] 2026-12-07 */
    free(wfrom);                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    free(wto);                                                                       /* [waw-decomp/bro1] 2026-12-07 */
    return result;                                                                   /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
int bro_remove_utf8(const char *path)                                                /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    wchar_t *wpath = widen(path);                                                    /* [waw-decomp/bro1] 2026-12-07 */
    int result = -1;                                                                 /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    if (wpath) {                                                                     /* [waw-decomp/bro1] 2026-12-07 */
        result = _wremove(wpath);                                                    /* [waw-decomp/bro1] 2026-12-07 */
        if (result != 0)                                                             /* [waw-decomp/bro1] 2026-12-07 */
            snprintf(last_error, sizeof last_error, "%s", strerror(errno));          /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                                /* [waw-decomp/bro1] 2026-12-07 */
    free(wpath);                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    return result;                                                                   /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
/* The values handed out, one a variable's name: kept, as getenv's are, [waw-decomp/bro1] 2026-12-07
 * and only replaced when the variable's value changes. */                           /* [waw-decomp/bro1] 2026-12-07 */
static struct env_value {                                                            /* [waw-decomp/bro1] 2026-12-07 */
    char *name, *value;                                                              /* [waw-decomp/bro1] 2026-12-07 */
} *env_values;                                                                       /* [waw-decomp/bro1] 2026-12-07 */
static size_t env_count, env_room;                                                   /* [waw-decomp/bro1] 2026-12-07 */
static SRWLOCK env_lock = SRWLOCK_INIT;                                              /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
const char *bro_getenv_utf8(const char *name)                                        /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    wchar_t *wname = widen(name);                                                    /* [waw-decomp/bro1] 2026-12-07 */
    const wchar_t *wvalue = wname ? _wgetenv(wname) : NULL;                          /* [waw-decomp/bro1] 2026-12-07 */
    char *value = wvalue ? narrow(wvalue) : NULL;                                    /* [waw-decomp/bro1] 2026-12-07 */
    const char *result = NULL;                                                       /* [waw-decomp/bro1] 2026-12-07 */
    size_t i;                                                                        /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    free(wname);                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    if (!value)                                                                      /* [waw-decomp/bro1] 2026-12-07 */
        return NULL;                                                                 /* [waw-decomp/bro1] 2026-12-07 */
    AcquireSRWLockExclusive(&env_lock);                                              /* [waw-decomp/bro1] 2026-12-07 */
    for (i = 0; i < env_count && strcmp(env_values[i].name, name); i++)              /* [waw-decomp/bro1] 2026-12-07 */
        ;                                                                            /* [waw-decomp/bro1] 2026-12-07 */
    if (i < env_count && !strcmp(env_values[i].value, value)) {                      /* [waw-decomp/bro1] 2026-12-07 */
        free(value);                    /* unchanged: the pointer given before [waw-decomp/bro1] 2026-12-07 */
        result = env_values[i].value;                                                /* [waw-decomp/bro1] 2026-12-07 */
    } else if (i < env_count) {                                                      /* [waw-decomp/bro1] 2026-12-07 */
        free(env_values[i].value);      /* changed, as getenv's would be [waw-decomp/bro1] 2026-12-07 */
        result = env_values[i].value = value;                                        /* [waw-decomp/bro1] 2026-12-07 */
    } else {                                                                         /* [waw-decomp/bro1] 2026-12-07 */
        if (env_count == env_room) {                                                 /* [waw-decomp/bro1] 2026-12-07 */
            size_t room = env_room ? env_room * 2 : 32;                              /* [waw-decomp/bro1] 2026-12-07 */
            struct env_value *more;                                                  /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
            more = (struct env_value *)realloc(env_values, room * sizeof *more);     /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
            if (more) {                                                              /* [waw-decomp/bro1] 2026-12-07 */
                env_values = more;                                                   /* [waw-decomp/bro1] 2026-12-07 */
                env_room = room;                                                     /* [waw-decomp/bro1] 2026-12-07 */
            }                                                                        /* [waw-decomp/bro1] 2026-12-07 */
        }                                                                            /* [waw-decomp/bro1] 2026-12-07 */
        if (env_count < env_room                                                     /* [waw-decomp/bro1] 2026-12-07 */
            && (env_values[env_count].name = _strdup(name)) != NULL) {               /* [waw-decomp/bro1] 2026-12-07 */
            env_values[env_count].value = value;                                     /* [waw-decomp/bro1] 2026-12-07 */
            result = env_values[env_count++].value;                                  /* [waw-decomp/bro1] 2026-12-07 */
        } else {                                                                     /* [waw-decomp/bro1] 2026-12-07 */
            free(value);                /* no room: as if not set [waw-decomp/bro1] 2026-12-07 */
        }                                                                            /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                                /* [waw-decomp/bro1] 2026-12-07 */
    ReleaseSRWLockExclusive(&env_lock);                                              /* [waw-decomp/bro1] 2026-12-07 */
    return result;                                                                   /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
int bro_find_each_utf8(const char *folder, const char *pattern,                      /* [waw-decomp/bro1] 2026-12-07 */
                       void (*fn)(const char *name, void *user), void *user)         /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    size_t length = strlen(folder) + strlen(pattern) + 2;                            /* [waw-decomp/bro1] 2026-12-07 */
    char *both = (char *)malloc(length);                                             /* [waw-decomp/bro1] 2026-12-07 */
    wchar_t *wboth;                                                                  /* [waw-decomp/bro1] 2026-12-07 */
    WIN32_FIND_DATAW found;                                                          /* [waw-decomp/bro1] 2026-12-07 */
    HANDLE h;                                                                        /* [waw-decomp/bro1] 2026-12-07 */
    int count = 0;                                                                   /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    if (!both)                                                                       /* [waw-decomp/bro1] 2026-12-07 */
        return -1;                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    snprintf(both, length, "%s\\%s", folder, pattern);                               /* [waw-decomp/bro1] 2026-12-07 */
    wboth = widen(both);                                                             /* [waw-decomp/bro1] 2026-12-07 */
    free(both);                                                                      /* [waw-decomp/bro1] 2026-12-07 */
    if (!wboth)                                                                      /* [waw-decomp/bro1] 2026-12-07 */
        return -1;                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    h = FindFirstFileW(wboth, &found);                                               /* [waw-decomp/bro1] 2026-12-07 */
    free(wboth);                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    if (h == INVALID_HANDLE_VALUE) {                                                 /* [waw-decomp/bro1] 2026-12-07 */
        DWORD code = GetLastError();                                                 /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
        if (code == ERROR_FILE_NOT_FOUND)   /* the folder is there, nothing matches [waw-decomp/bro1] 2026-12-07 */
            return 0;                                                                /* [waw-decomp/bro1] 2026-12-07 */
        note_windows_error(code);                                                    /* [waw-decomp/bro1] 2026-12-07 */
        return -1;                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                                /* [waw-decomp/bro1] 2026-12-07 */
    do {                                                                             /* [waw-decomp/bro1] 2026-12-07 */
        char *name = narrow(found.cFileName);                                        /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
        if (name) {                                                                  /* [waw-decomp/bro1] 2026-12-07 */
            fn(name, user);                                                          /* [waw-decomp/bro1] 2026-12-07 */
            free(name);                                                              /* [waw-decomp/bro1] 2026-12-07 */
            count++;                                                                 /* [waw-decomp/bro1] 2026-12-07 */
        }                                                                            /* [waw-decomp/bro1] 2026-12-07 */
    } while (FindNextFileW(h, &found));                                              /* [waw-decomp/bro1] 2026-12-07 */
    FindClose(h);                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    return count;                                                                    /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
int bro_program_path_utf8(char *out, size_t size)                                    /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    static wchar_t wide[32768];                                                      /* [waw-decomp/bro1] 2026-12-07 */
    DWORD n = GetModuleFileNameW(NULL, wide, (DWORD)(sizeof wide / sizeof wide[0])); /* [waw-decomp/bro1] 2026-12-07 */
    int bytes;                                                                       /* [waw-decomp/bro1] 2026-12-07 */
    char *slash;                                                                     /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    out[0] = '\0';                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    if (n == 0 || n >= sizeof wide / sizeof wide[0]) {                               /* [waw-decomp/bro1] 2026-12-07 */
        note_windows_error(GetLastError());                                          /* [waw-decomp/bro1] 2026-12-07 */
        return -1;                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                                /* [waw-decomp/bro1] 2026-12-07 */
    bytes = WideCharToMultiByte(CP_UTF8, 0, wide, -1, out, (int)size, NULL, NULL);   /* [waw-decomp/bro1] 2026-12-07 */
    if (bytes <= 0) {                   /* too long for out [waw-decomp/bro1] 2026-12-07 */
        out[0] = '\0';                                                               /* [waw-decomp/bro1] 2026-12-07 */
        note_windows_error(GetLastError());                                          /* [waw-decomp/bro1] 2026-12-07 */
        return -1;                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                                /* [waw-decomp/bro1] 2026-12-07 */
    for (slash = out; *slash; slash++)                                               /* [waw-decomp/bro1] 2026-12-07 */
        if (*slash == '\\')                                                          /* [waw-decomp/bro1] 2026-12-07 */
            *slash = '/';                                                            /* [waw-decomp/bro1] 2026-12-07 */
    return 0;                                                                        /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
int bro_args_utf8(int *argc, char ***argv)                                           /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    typedef wchar_t **(WINAPI *split_fn)(const wchar_t *, int *);                    /* [waw-decomp/bro1] 2026-12-07 */
    /* shell32's CommandLineToArgvW, loaded as bro_relaunch.c loads it */            /* [waw-decomp/bro1] 2026-12-07 */
    HMODULE shell = LoadLibraryW(L"shell32.dll");                                    /* [waw-decomp/bro1] 2026-12-07 */
    split_fn split = shell ? (split_fn)(void (*)(void))                              /* [waw-decomp/bro1] 2026-12-07 */
        GetProcAddress(shell, "CommandLineToArgvW") : NULL;                          /* [waw-decomp/bro1] 2026-12-07 */
    int wargc = 0, i = 0;                                                            /* [waw-decomp/bro1] 2026-12-07 */
    wchar_t **wargv = split ? split(GetCommandLineW(), &wargc) : NULL;               /* [waw-decomp/bro1] 2026-12-07 */
    char **out;                                                                      /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    if (!wargv || wargc < 1) {                                                       /* [waw-decomp/bro1] 2026-12-07 */
        note_windows_error(wargv ? ERROR_BAD_ARGUMENTS : GetLastError());            /* [waw-decomp/bro1] 2026-12-07 */
        if (wargv)                                                                   /* [waw-decomp/bro1] 2026-12-07 */
            LocalFree(wargv);                                                        /* [waw-decomp/bro1] 2026-12-07 */
        return -1;                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                                /* [waw-decomp/bro1] 2026-12-07 */
    if ((out = (char **)calloc((size_t)wargc + 1, sizeof *out)) != NULL)             /* [waw-decomp/bro1] 2026-12-07 */
        for (; i < wargc && (out[i] = narrow(wargv[i])) != NULL; i++)                /* [waw-decomp/bro1] 2026-12-07 */
            ;                                                                        /* [waw-decomp/bro1] 2026-12-07 */
    LocalFree(wargv);                                                                /* [waw-decomp/bro1] 2026-12-07 */
    if (!out || i < wargc) {    /* out of memory: argv as it was */                  /* [waw-decomp/bro1] 2026-12-07 */
        while (out && i > 0)                                                         /* [waw-decomp/bro1] 2026-12-07 */
            free(out[--i]);                                                          /* [waw-decomp/bro1] 2026-12-07 */
        free(out);                                                                   /* [waw-decomp/bro1] 2026-12-07 */
        snprintf(last_error, sizeof last_error, "out of memory");                    /* [waw-decomp/bro1] 2026-12-07 */
        return -1;                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                                /* [waw-decomp/bro1] 2026-12-07 */
    *argc = wargc;                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    *argv = out;                /* argv[argc] is NULL, as main's is */               /* [waw-decomp/bro1] 2026-12-07 */
    return 0;                                                                        /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
#else   /* Linux: bytes are bytes [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
static void note_errno(void)                                                         /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    snprintf(last_error, sizeof last_error, "%s", strerror(errno));                  /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
FILE *bro_fopen_utf8(const char *path, const char *mode)                             /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    FILE *f = fopen(path, mode);                                                     /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    if (!f)                                                                          /* [waw-decomp/bro1] 2026-12-07 */
        note_errno();                                                                /* [waw-decomp/bro1] 2026-12-07 */
    return f;                                                                        /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
int bro_file_sync(FILE *f)                                                           /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    if (fflush(f) != 0 || fsync(fileno(f)) != 0) {                                   /* [waw-decomp/bro1] 2026-12-07 */
        note_errno();                                                                /* [waw-decomp/bro1] 2026-12-07 */
        return -1;                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                                /* [waw-decomp/bro1] 2026-12-07 */
    return 0;                                                                        /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
int bro_rename_replace(const char *from, const char *to)                             /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    const char *slash = strrchr(to, '/');                                            /* [waw-decomp/bro1] 2026-12-07 */
    char folder[4096];                                                               /* [waw-decomp/bro1] 2026-12-07 */
    int fd;                                                                          /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    if (rename(from, to) != 0) {                                                     /* [waw-decomp/bro1] 2026-12-07 */
        note_errno();                                                                /* [waw-decomp/bro1] 2026-12-07 */
        return -1;                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                                /* [waw-decomp/bro1] 2026-12-07 */
    /* the rename itself on the disk too (best effort: some file systems [waw-decomp/bro1] 2026-12-07
     * refuse a folder's fsync, and the rename is done either way) */                /* [waw-decomp/bro1] 2026-12-07 */
    if (slash && (size_t)(slash - to) < sizeof folder) {                             /* [waw-decomp/bro1] 2026-12-07 */
        memcpy(folder, to, (size_t)(slash - to));                                    /* [waw-decomp/bro1] 2026-12-07 */
        folder[slash - to] = '\0';                                                   /* [waw-decomp/bro1] 2026-12-07 */
    } else {                                                                         /* [waw-decomp/bro1] 2026-12-07 */
        snprintf(folder, sizeof folder, ".");                                        /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                                /* [waw-decomp/bro1] 2026-12-07 */
    if (!folder[0])                                                                  /* [waw-decomp/bro1] 2026-12-07 */
        snprintf(folder, sizeof folder, "/");                                        /* [waw-decomp/bro1] 2026-12-07 */
    if ((fd = open(folder, O_RDONLY | O_DIRECTORY | O_CLOEXEC)) >= 0) {              /* [waw-decomp/bro1] 2026-12-07 */
        fsync(fd);                                                                   /* [waw-decomp/bro1] 2026-12-07 */
        close(fd);                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                                /* [waw-decomp/bro1] 2026-12-07 */
    return 0;                                                                        /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
int bro_remove_utf8(const char *path)                                                /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    int result = remove(path);                                                       /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    if (result != 0)                                                                 /* [waw-decomp/bro1] 2026-12-07 */
        note_errno();                                                                /* [waw-decomp/bro1] 2026-12-07 */
    return result;                                                                   /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
const char *bro_getenv_utf8(const char *name)                                        /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    return getenv(name);                                                             /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
int bro_find_each_utf8(const char *folder, const char *pattern,                      /* [waw-decomp/bro1] 2026-12-07 */
                       void (*fn)(const char *name, void *user), void *user)         /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    DIR *dir = opendir(folder);                                                      /* [waw-decomp/bro1] 2026-12-07 */
    struct dirent *entry;                                                            /* [waw-decomp/bro1] 2026-12-07 */
    int count = 0;                                                                   /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    if (!dir) {                                                                      /* [waw-decomp/bro1] 2026-12-07 */
        note_errno();                                                                /* [waw-decomp/bro1] 2026-12-07 */
        return -1;                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                                /* [waw-decomp/bro1] 2026-12-07 */
    while ((entry = readdir(dir)) != NULL) {                                         /* [waw-decomp/bro1] 2026-12-07 */
        if (fnmatch(pattern, entry->d_name, 0) == 0) {                               /* [waw-decomp/bro1] 2026-12-07 */
            fn(entry->d_name, user);                                                 /* [waw-decomp/bro1] 2026-12-07 */
            count++;                                                                 /* [waw-decomp/bro1] 2026-12-07 */
        }                                                                            /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                                /* [waw-decomp/bro1] 2026-12-07 */
    closedir(dir);                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    return count;                                                                    /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
int bro_program_path_utf8(char *out, size_t size)                                    /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    ssize_t n = readlink("/proc/self/exe", out, size - 1);                           /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
    if (n <= 0) {                                                                    /* [waw-decomp/bro1] 2026-12-07 */
        out[0] = '\0';                                                               /* [waw-decomp/bro1] 2026-12-07 */
        note_errno();                                                                /* [waw-decomp/bro1] 2026-12-07 */
        return -1;                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    }                                                                                /* [waw-decomp/bro1] 2026-12-07 */
    out[n] = '\0';                                                                   /* [waw-decomp/bro1] 2026-12-07 */
    return 0;                                                                        /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
int bro_args_utf8(int *argc, char ***argv)                                           /* [waw-decomp/bro1] 2026-12-07 */
{                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
    (void)argc;                 /* Linux's are bytes, as given */                    /* [waw-decomp/bro1] 2026-12-07 */
    (void)argv;                                                                      /* [waw-decomp/bro1] 2026-12-07 */
    return 0;                                                                        /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
#endif                                                                               /* [waw-decomp/bro1] 2026-12-07 */
