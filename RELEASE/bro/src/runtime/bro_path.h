/* Big Red One: file names as UTF-8 on every system (bro_path.c). [waw-decomp/bro1] 2026-12-07
 * [waw-decomp/bro1] 2026-12-07
 * Windows' fopen, rename, getenv and FindFirstFileA take the ANSI code page, [waw-decomp/bro1] 2026-12-07
 * so a folder named with an e-acute or kanji (bro.toml's own folder, an HD [waw-decomp/bro1] 2026-12-07
 * texture folder) could not be opened; and rename() there won't replace a [waw-decomp/bro1] 2026-12-07
 * file, so bro.toml was removed first and lost when the rename then failed. [waw-decomp/bro1] 2026-12-07
 * These take and give UTF-8 (the wide calls inside on Windows) and replace [waw-decomp/bro1] 2026-12-07
 * a file in one step. On Linux they are the plain calls. */                         /* [waw-decomp/bro1] 2026-12-07 */
#pragma once                                                                         /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
#include <stddef.h>                                                                  /* [waw-decomp/bro1] 2026-12-07 */
#include <stdio.h>                                                                   /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
#ifdef __cplusplus                                                                   /* [waw-decomp/bro1] 2026-12-07 */
extern "C" {                                                                         /* [waw-decomp/bro1] 2026-12-07 */
#endif                                                                               /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
/* fopen with a UTF-8 path (mode as fopen's); NULL on failure. [waw-decomp/bro1] 2026-12-07 */
FILE *bro_fopen_utf8(const char *path, const char *mode);                            /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
/* The stream's bytes on the disk: fflush, then fsync (Linux) or [waw-decomp/bro1] 2026-12-07
 * _commit (Windows: FlushFileBuffers). 0 when done. Before a rename, [waw-decomp/bro1] 2026-12-07
 * so a crash can't leave the new name on an empty file. */                          /* [waw-decomp/bro1] 2026-12-07 */
int bro_file_sync(FILE *f);                                                          /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
/* from takes to's place in one step: to, if there, is replaced, never [waw-decomp/bro1] 2026-12-07
 * removed first. 0 when done; on failure both files are as they were. [waw-decomp/bro1] 2026-12-07
 * Windows: MoveFileExW(REPLACE_EXISTING | WRITE_THROUGH); Linux: rename, [waw-decomp/bro1] 2026-12-07
 * then the folder synced. */                                                        /* [waw-decomp/bro1] 2026-12-07 */
int bro_rename_replace(const char *from, const char *to);                            /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
/* remove with a UTF-8 path; 0 when removed. [waw-decomp/bro1] 2026-12-07 */
int bro_remove_utf8(const char *path);                                               /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
/* getenv, its value as UTF-8 (Windows: the wide environment, converted). [waw-decomp/bro1] 2026-12-07
 * The pointer stays good until that variable's value changes. */                    /* [waw-decomp/bro1] 2026-12-07 */
const char *bro_getenv_utf8(const char *name);                                       /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
/* Each name in folder that matches pattern ("*.png"; Windows matches [waw-decomp/bro1] 2026-12-07
 * without case, as FindFirstFile does), as UTF-8, to fn. The number of [waw-decomp/bro1] 2026-12-07
 * names, or -1 when the folder can't be read. */                                    /* [waw-decomp/bro1] 2026-12-07 */
int bro_find_each_utf8(const char *folder, const char *pattern,                      /* [waw-decomp/bro1] 2026-12-07 */
                       void (*fn)(const char *name, void *user), void *user);        /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
/* The running program's own file as UTF-8, '/' as separators. 0: found. [waw-decomp/bro1] 2026-12-07 */
int bro_program_path_utf8(char *out, size_t size);                                   /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
/* The program's arguments as UTF-8. Windows gives main its argv in the [waw-decomp/bro1] 2026-12-07
 * ANSI code page (a folder named with kanji: '?'s); this reads the wide [waw-decomp/bro1] 2026-12-07
 * command line (GetCommandLineW, CommandLineToArgvW) and puts UTF-8 [waw-decomp/bro1] 2026-12-07
 * copies in *argc and *argv, kept for the run. Linux: left as they are. [waw-decomp/bro1] 2026-12-07
 * 0 when done; on failure *argc and *argv are as they were. */                      /* [waw-decomp/bro1] 2026-12-07 */
int bro_args_utf8(int *argc, char ***argv);                                          /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
/* Why this thread's last failed call here failed (the system's words). [waw-decomp/bro1] 2026-12-07 */
const char *bro_path_error(void);                                                    /* [waw-decomp/bro1] 2026-12-07 */
                                                                                     /* [waw-decomp/bro1] 2026-12-07 */
#ifdef __cplusplus                                                                   /* [waw-decomp/bro1] 2026-12-07 */
}                                                                                    /* [waw-decomp/bro1] 2026-12-07 */
#endif                                                                               /* [waw-decomp/bro1] 2026-12-07 */
