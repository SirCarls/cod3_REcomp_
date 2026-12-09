/* Big Red One: the game's XAPI file and save-game calls done natively (WS1 files/saves).
 *
 * [waw-decomp/bro1-native1] 2026-12-01 (owner: native only). Design, per call: proof/NATIVE-WS1-FILES.md.
 *
 * Each bro_xapi_* entry below stands in for one lifted XAPI function (stand_in_functions.tsv, "native NAME"): it reads
 * its stdcall arguments from the guest stack ([esp] the return address, arguments from [esp+4]), sets eax and pops the
 * stack as the original's "ret N" does. Handles it makes are tagged 0x46xxxxxx ("F"), distinct from the kernel
 * bridge's 0x48xxxxxx tokens, its synthetic 0xDEAD0001 / 0xBEEF0010 and the -1 / -2 pseudo-handles. Every entry that
 * takes a handle passes a handle that isn't its own to the game's own (lifted) function, so kernel handles keep working
 * exactly as before. BRO_XAPI_FILES=0 sends every call to the lifted functions (A/B runs).
 *
 * The pure helpers at the end need no game and no guest memory; xplat/tests can check them alone. */
#ifndef BRO_XAPI_FILES_H
#define BRO_XAPI_FILES_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- stand-ins: files (XAPI address, stdcall bytes popped) --------------------------------------------------------- */
void bro_xapi_create_file_a(void);          /* CreateFileA 0x001E7D56, ret 28 */
void bro_xapi_read_file(void);              /* ReadFile 0x001E7F2A, ret 20 */
void bro_xapi_write_file(void);             /* WriteFile 0x001E8017, ret 20 */
void bro_xapi_read_file_ex(void);           /* ReadFileEx 0x001E8398, ret 20 */
void bro_xapi_write_file_ex(void);          /* WriteFileEx 0x001E83E9, ret 20 */
void bro_xapi_get_overlapped_result(void);  /* GetOverlappedResult 0x001E7CF1, ret 16 */
void bro_xapi_cancel_io(void);              /* CancelIo 0x001E86F2, ret 4 */
void bro_xapi_set_file_pointer(void);       /* SetFilePointer 0x001E8171, ret 16 */
void bro_xapi_set_file_pointer_ex(void);    /* SetFilePointerEx 0x001E826B, ret 20 */
void bro_xapi_get_file_size(void);          /* GetFileSize 0x001E84E1, ret 8 */
void bro_xapi_get_file_size_ex(void);       /* GetFileSizeEx 0x001E835A, ret 8 */
void bro_xapi_set_end_of_file(void);        /* SetEndOfFile 0x001E80ED, ret 4 */
void bro_xapi_flush_file_buffers(void);     /* FlushFileBuffers 0x001E8333, ret 4 */
void bro_xapi_get_file_sort_key(void);      /* XGetFilePhysicalSortKey 0x001E843A, ret 4 */
void bro_xapi_close_handle(void);           /* CloseHandle 0x001E7B0B, ret 4 */
void bro_xapi_find_first_file_a(void);      /* FindFirstFileA 0x001E79AD, ret 8 */
void bro_xapi_find_next_file_a(void);       /* FindNextFileA 0x001E7ABA, ret 8 */
void bro_xapi_find_close(void);             /* XFindClose 0x001E9440 (FindClose), ret 4 */
void bro_xapi_delete_file_a(void);          /* DeleteFileA 0x001E9E84, ret 4 */
void bro_xapi_create_directory_a(void);     /* CreateDirectoryA 0x001ED5D0, ret 8 */
void bro_xapi_remove_directory_a(void);     /* RemoveDirectoryA 0x001ED63C, ret 4 */
void bro_xapi_get_disk_free_space_ex_a(void); /* GetDiskFreeSpaceExA 0x001E9827, ret 16 */
void bro_xapi_get_file_attributes_ex_a(void); /* GetFileAttributesExA 0x001E9E02, ret 12 */
void bro_xapi_get_disk_cluster_size_a(void);  /* XGetDiskClusterSizeA 0x001E9CC8, ret 4 */
void bro_xapi_wait_for_single_object_ex(void); /* WaitForSingleObjectEx 0x001E8615, ret 12 (optional row) */

/* ---- stand-ins: save games and the utility drive ----------------------------------------------------------------- */
void bro_xapi_create_save_game(void);       /* XCreateSaveGame 0x001E8FBC, ret 24 */
void bro_xapi_delete_save_game(void);       /* XDeleteSaveGame 0x001E921F, ret 8 */
void bro_xapi_find_first_save_game(void);   /* XFindFirstSaveGame 0x001E92EF, ret 8 */
void bro_xapi_find_next_save_game(void);    /* XFindNextSaveGame 0x001E93F9, ret 8 */
void bro_xapi_mount_utility_drive(void);    /* XMountUtilityDrive 0x001E9B66, ret 4 */

/* ---- pure helpers (no guest memory, no files) -------------------------------------------------------------------- */

/* XapiSaveGameHashEncode 0x001E8B82: a save's folder name from its UTF-16 name. h = 0; for each character c,
 * h = (h * 65536 + c) mod (2^48 - 59); the folder is h as 12 upper-case hex digits. `out` gets 13 bytes. */
uint64_t bro_xapi_save_name_hash(const uint16_t *name, size_t chars);
void bro_xapi_save_folder_name(const uint16_t *name, size_t chars, char out[13]);

/* FATX-style name match: '*' any run, '?' one character, ASCII letters without case. An empty pattern (XAPI's "*.*")
 * matches everything. 1 on a match. */
int bro_xapi_name_matches(const char *pattern, const char *name);

/* XapiFindValueInMetaFile 0x001E8C5C over a SaveMeta.xbx body (the UTF-16 text after its byte-order mark): the value
 * of the first line holding `key` followed by '=' and ending in "\r\n", at most out_chars - 1 characters, NUL ended.
 * 1 when found. */
int bro_xapi_meta_value(const uint16_t *text, size_t chars, const uint16_t *key, uint16_t *out, size_t out_chars);

/* SaveMeta.xbx as XCreateSaveGame writes it: 0xFEFF "Name=" name "\r\n" ["NoCopy=1\r\n"], cut to 151 characters as
 * its 152-character _snwprintf buffer cuts it. Returns the characters written to out (no NUL). */
size_t bro_xapi_meta_text(const uint16_t *name, size_t chars, int no_copy, uint16_t out[152]);

/* RtlNtStatusToDosError as this port's kernel answers it (kernel_rtl.c), plus the statuses its table lacks that this
 * layer can produce, with the console's answers: sharing violation 32, disk full 112, directory not empty 145, file
 * is a directory 5, invalid device request 1, access violation 998. Anything else: 317, as the kernel answers. */
uint32_t bro_xapi_dos_error(uint32_t status);

#ifdef __cplusplus
}
#endif

#endif /* BRO_XAPI_FILES_H */
