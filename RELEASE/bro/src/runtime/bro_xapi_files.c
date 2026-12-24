/* Big Red One: the game's XAPI file and save-game calls done natively (WS1 files/saves).
 *
 * [waw-decomp/bro1-native1] 2026-12-01 (owner: native only, no stand-in as a final state). Before this, every file call
 * the game made went game -> lifted XAPI (CreateFileA 0x001E7D56 ...) -> kernel thunk -> kernel_bridge.c ->
 * kernel_file.c (Nt* written over POSIX or Win32). Here the XAPI call itself is plain C over xplat (UTF-8 paths, the
 * wide Windows calls under xplat_fopen / xplat_opendir), with no Nt* call and no kernel handle in between.
 *
 * What stays the same, and why (proof/NATIVE-WS1-FILES.md has the per-call detail):
 *  - Paths: every guest path goes through the kernel's own map, xbox_translate_path (kernel_path.c: D:\ the disc
 *    folder, U:/T: through the title's own drive links to <save dir>/UDATA|TDATA/<title id>, Z: <save dir>/Cache,
 *    the Linux case fix), so every file, and every existing save, is found where it was.
 *  - Results: each function returns, sets the guest's last error (the same TLS word the game's GetLastError
 *    0x001E7C84 reads) and fills the caller's structures as the lifted XAPI code does over the port's kernel; where
 *    that kernel differed from the console the choice is written at the place (the design note lists them).
 *  - Asynchronous I/O: every request completes before the call returns, as the port's kernel does. An
 *    overlapped read on a handle opened with FILE_FLAG_OVERLAPPED answers ERROR_IO_PENDING as on the console, the
 *    OVERLAPPED already final (RECOMP_ASYNC_IO=0: TRUE at once, as the port's kernel). ReadFileEx / WriteFileEx completions go into the kernel's own per-thread APC queue
 *    (xbox_QueueIoApc, the one-function export the WS1 kernel patch adds), so they run at the game's next alertable
 *    wait or at frame end (xbox_RunDeferredIoApcs) exactly as before, through the same NtUserIoApcDispatcher.
 *  - Handles: 0x46xxxxxx tokens (tag, 12-bit generation, 12-bit slot). Every entry that takes a handle passes any
 *    other value to the game's own lifted function, so events, threads and kernel-opened files are untouched.
 *
 * BRO_XAPI_FILES=0: every entry runs the game's own lifted function (A/B runs, and the way back). */
#if !defined(_WIN32) && !defined(_FILE_OFFSET_BITS)
#define _FILE_OFFSET_BITS 64
#endif

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <io.h>
#else
#include <sys/statvfs.h>
#include <sys/types.h>
#include <unistd.h>
#endif

#include <errno.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "xplat/xplat.h"
#include "bro_xapi_files.h"

/* ---- what this file needs from the kernel (declared here, not by including kernel.h and its Win32 world) -------- */

/* kernel_path.c: the guest path map. Win32 backend: UTF-16 out; POSIX: bytes. TRUE (nonzero) on success. */
#if defined(_WIN32)
int xbox_translate_path(const char *xbox_path, wchar_t *host_path_buf, unsigned long buf_size);
#else
int xbox_translate_path(const char *xbox_path, char *host_path_buf, uint32_t buf_size);
#endif
/* xbox_memory_layout.c: bytes of guest address space mapped from 0. */
size_t xbox_GetMappedSize(void);
/* kernel_bridge.c: run this thread's deferred file-I/O APCs now (as an alertable wait does); how many ran. */
int xbox_RunDeferredIoApcs(void);
/* kernel_bridge.c, added by the WS1 kernel patch (NATIVE-WS1-FILES.md, "Kernel patch"): a file-I/O completion into
 * the kernel's per-thread queue, delivered as bridge_complete_file_io delivers one (deferred in BRO). */
void xbox_QueueIoApc(uint32_t apc_routine, uint32_t apc_context, uint32_t iostatus);

/* The game's own functions, kept by the recompiler as sub_X_lifted for every address in the stand-in table. */
void sub_001E7D56_lifted(void);     /* CreateFileA */
void sub_001E7F2A_lifted(void);     /* ReadFile */
void sub_001E8017_lifted(void);     /* WriteFile */
void sub_001E8398_lifted(void);     /* ReadFileEx */
void sub_001E83E9_lifted(void);     /* WriteFileEx */
void sub_001E7CF1_lifted(void);     /* GetOverlappedResult */
void sub_001E86F2_lifted(void);     /* CancelIo */
void sub_001E8171_lifted(void);     /* SetFilePointer */
void sub_001E826B_lifted(void);     /* SetFilePointerEx */
void sub_001E84E1_lifted(void);     /* GetFileSize */
void sub_001E835A_lifted(void);     /* GetFileSizeEx */
void sub_001E80ED_lifted(void);     /* SetEndOfFile */
void sub_001E8333_lifted(void);     /* FlushFileBuffers */
void sub_001E843A_lifted(void);     /* XGetFilePhysicalSortKey */
void sub_001E7B0B_lifted(void);     /* CloseHandle */
void sub_001E79AD_lifted(void);     /* FindFirstFileA */
void sub_001E7ABA_lifted(void);     /* FindNextFileA */
void sub_001E9440_lifted(void);     /* XFindClose */
void sub_001E9E84_lifted(void);     /* DeleteFileA */
void sub_001ED5D0_lifted(void);     /* CreateDirectoryA */
void sub_001ED63C_lifted(void);     /* RemoveDirectoryA */
void sub_001E9827_lifted(void);     /* GetDiskFreeSpaceExA */
void sub_001E9E02_lifted(void);     /* GetFileAttributesExA */
void sub_001E9CC8_lifted(void);     /* XGetDiskClusterSizeA */
void sub_001E8615_lifted(void);     /* WaitForSingleObjectEx (only with BRO_XAPI_WAIT_ROW) */
void sub_001E8FBC_lifted(void);     /* XCreateSaveGame */
void sub_001E921F_lifted(void);     /* XDeleteSaveGame */
void sub_001E92EF_lifted(void);     /* XFindFirstSaveGame */
void sub_001E93F9_lifted(void);     /* XFindNextSaveGame */
void sub_001E9B66_lifted(void);     /* XMountUtilityDrive */

/* ---- the game's addresses ---------------------------------------------------------------------------------------- */

#define XAPI_TLS_INDEX          0x009268B0u /* _tls_index: SetLastError 0x001E7CAC reads it */
#define XAPI_LAST_ERROR_OFFSET  8u          /* the last error in XAPI's per-thread block */
#define XAPI_SET_EVENT          0x001E857Du /* SetEvent(event), stdcall */
#define THUNK_IO_APC_DISPATCHER 0x007B3168u /* import slot of NtUserIoApcDispatcher (ordinal 232): ReadFileEx's APC */

/* ---- NT statuses and Win32 errors (the XDK's values; XB_ so that <windows.h>'s own names never clash) ----------- */

#define XB_STATUS_SUCCESS                0x00000000u
#define XB_STATUS_PENDING                0x00000103u
#define XB_STATUS_NO_MORE_FILES          0x80000006u
#define XB_STATUS_UNSUCCESSFUL           0xC0000001u
#define XB_STATUS_INVALID_HANDLE         0xC0000008u
#define XB_STATUS_INVALID_PARAMETER      0xC000000Du
#define XB_STATUS_INVALID_DEVICE_REQUEST 0xC0000010u
#define XB_STATUS_END_OF_FILE            0xC0000011u
#define XB_STATUS_NO_MEMORY              0xC0000017u
#define XB_STATUS_ACCESS_DENIED          0xC0000022u
#define XB_STATUS_OBJECT_NAME_NOT_FOUND  0xC0000034u
#define XB_STATUS_OBJECT_NAME_COLLISION  0xC0000035u
#define XB_STATUS_OBJECT_PATH_NOT_FOUND  0xC000003Au
#define XB_STATUS_SHARING_VIOLATION      0xC0000043u
#define XB_STATUS_DISK_FULL              0xC000007Fu
#define XB_STATUS_INSUFFICIENT_RESOURCES 0xC000009Au
#define XB_STATUS_FILE_IS_A_DIRECTORY    0xC00000BAu
#define XB_STATUS_DIRECTORY_NOT_EMPTY    0xC0000101u

#define XB_ERROR_SUCCESS            0u
#define XB_ERROR_INVALID_FUNCTION   1u
#define XB_ERROR_FILE_NOT_FOUND     2u
#define XB_ERROR_PATH_NOT_FOUND     3u
#define XB_ERROR_ACCESS_DENIED      5u
#define XB_ERROR_INVALID_HANDLE     6u
#define XB_ERROR_NOT_ENOUGH_MEMORY  8u
#define XB_ERROR_NO_MORE_FILES      18u
#define XB_ERROR_GEN_FAILURE        31u
#define XB_ERROR_SHARING_VIOLATION  32u
#define XB_ERROR_HANDLE_EOF         38u
#define XB_ERROR_FILE_EXISTS        80u
#define XB_ERROR_CANNOT_MAKE        82u
#define XB_ERROR_INVALID_PARAMETER  87u
#define XB_ERROR_DISK_FULL          112u
#define XB_ERROR_NEGATIVE_SEEK      131u
#define XB_ERROR_DIR_NOT_EMPTY      145u
#define XB_ERROR_ALREADY_EXISTS     183u
#define XB_ERROR_MR_MID_NOT_FOUND   317u
#define XB_ERROR_IO_INCOMPLETE      996u
#define XB_ERROR_IO_PENDING         997u
#define XB_ERROR_NO_MATCH           1169u      /* 0x491: XapiVerifyGameName's "not this save" */
#define XB_ERROR_NO_SYSTEM_RESOURCES 1450u

#define XB_INVALID_HANDLE           0xFFFFFFFFu
#define XB_WAIT_OBJECT_0            0x00000000u
#define XB_WAIT_IO_COMPLETION       0x000000C0u

/* CreateFileA's arguments */
#define XB_GENERIC_READ             0x80000000u
#define XB_GENERIC_WRITE            0x40000000u
#define XB_GENERIC_ALL              0x10000000u
#define XB_FILE_READ_DATA           0x00000001u
#define XB_FILE_WRITE_DATA          0x00000002u
#define XB_FILE_APPEND_DATA         0x00000004u
#define XB_FILE_EXECUTE             0x00000020u
#define XB_DELETE_ACCESS            0x00010000u
#define XB_FILE_SHARE_READ          0x00000001u
#define XB_FILE_SHARE_WRITE         0x00000002u
#define XB_FILE_SHARE_DELETE        0x00000004u
#define XB_CREATE_NEW               1u
#define XB_CREATE_ALWAYS            2u
#define XB_OPEN_EXISTING            3u
#define XB_OPEN_ALWAYS              4u
#define XB_TRUNCATE_EXISTING        5u
#define XB_FILE_FLAG_OVERLAPPED       0x40000000u
#define XB_FILE_FLAG_DELETE_ON_CLOSE  0x04000000u
#define XB_FILE_FLAG_BACKUP_SEMANTICS 0x02000000u
/* IO_STATUS_BLOCK.Information after NtCreateFile; CreateFileA reads it for ERROR_ALREADY_EXISTS */
#define XB_FILE_OPENED              1u
#define XB_FILE_CREATED             2u
#define XB_FILE_OVERWRITTEN         3u

#define XB_FILE_ATTRIBUTE_DIRECTORY 0x00000010u
#define XB_FILE_ATTRIBUTE_NORMAL    0x00000080u

/* FATX geometry the port's kernel reports for every volume (kernel_file.c: 512-byte sectors, 32 a cluster). */
#define XBOX_CLUSTER_BYTES       16384u

/* WIN32_FIND_DATAA (Xbox: ANSI names), as XapiDirectoryInformationToFindData 0x001E7941 fills it */
#define FIND_ATTRIBUTES          0x000u
#define FIND_CREATION_TIME       0x004u
#define FIND_ACCESS_TIME         0x00Cu
#define FIND_WRITE_TIME          0x014u
#define FIND_SIZE_HIGH           0x01Cu
#define FIND_SIZE_LOW            0x020u
#define FIND_FILE_NAME           0x02Cu     /* CHAR[260] */
#define FIND_ALTERNATE_NAME      0x130u     /* CHAR[14]: only its first byte is written (0) */
#define FIND_DATA_BYTES          0x13Eu
/* XGAME_FIND_DATA: WIN32_FIND_DATAA (padded to 0x140), szSaveGameDirectory[260], szSaveGameName WCHAR[128] */
#define SAVE_FIND_DIRECTORY      0x140u
#define SAVE_FIND_NAME           0x244u
#define SAVE_FIND_BYTES          0x344u
#define SAVE_NAME_CHARS          128u       /* MAX_GAMENAME, the 0x80 XapiFillInSaveGameData passes */
#define SAVE_NAME_READ           512u       /* a name as the game passes it: hashed whole, as the lifted code does */

/* OVERLAPPED: Internal (the request's status), InternalHigh (bytes), Offset, OffsetHigh, hEvent */
#define OV_INTERNAL              0x00u
#define OV_INTERNAL_HIGH         0x04u
#define OV_OFFSET                0x08u
#define OV_OFFSET_HIGH           0x0Cu
#define OV_EVENT                 0x10u

/* ---- sizes -------------------------------------------------------------------------------------------------------- */

#define GUEST_PATH_MAX   1024   /* a guest ANSI path, NUL included (XAPI copies into 260-296 byte buffers) */
#define HOST_PATH_MAX    2048   /* a translated host path, UTF-8 */
#define PATTERN_MAX      128
#define META_READ_MAX    4096   /* SaveMeta.xbx is ~150 bytes; the lifted parser reads 280 at a time */

/* ---- the switch ---------------------------------------------------------------------------------------------------- */

static int native_on(void)
{
    static atomic_int state;        /* 0 not read yet, 1 on, 2 off */
    int s = atomic_load(&state);

    if (!s) {
        char value[16];
        s = (xplat_getenv("BRO_XAPI_FILES", value, sizeof value) == 0 && strcmp(value, "0") == 0) ? 2 : 1;
        atomic_store(&state, s);
        if (s == 2)
            fprintf(stderr, "[xapi-files] BRO_XAPI_FILES=0: the game's own XAPI file functions run\n");
    }
    return s == 1;
}

/* The console's answer for a read on a handle opened with FILE_FLAG_OVERLAPPED: FALSE with ERROR_IO_PENDING. On
 * unless RECOMP_ASYNC_IO=0.
 * [waw-decomp/bro1-native1] 2026-12-15: it was off unless RECOMP_ASYNC_IO was set (as kernel_bridge.c has it), and no
 * saved profile could be loaded: the save reader (0x000D1F90, one 512-byte piece a frame) takes a read that answers
 * TRUE as the end of the file, so it stopped after 1,024 of 16,384 bytes, the signature failed and the menu said
 * "Profile appears to be damaged". Save_OpenFile 0x000D18E0 is the only opener with that flag outside Xbox Live. */
static int async_contract_on(void)
{
    static atomic_int state;
    int s = atomic_load(&state);

    if (!s) {
        char value[16];
        s = (xplat_getenv("RECOMP_ASYNC_IO", value, sizeof value) == 0 && strcmp(value, "0") == 0) ? 2 : 1;
        atomic_store(&state, s);
    }
    return s == 1;
}

/* ---- guest stack, memory and registers ----------------------------------------------------------------------------- */

static uint32_t arg(uint32_t n)
{
    return MEM32(g_esp + 4u + 4u * n);
}

/* What the original's "ret N" leaves: eax, and the return address and N bytes of arguments taken off. */
static void finish(uint32_t eax, uint32_t arg_count)
{
    /* BRO_XAPI_TRACE=1 (debug, 2026-12-07: the k load failure): the first 600 native answers, each with its call
     * site (the return address), first arguments and result, so a run shows which answer the game didn't take. */
    static atomic_int trace = -1, lines;
    if (atomic_load(&trace) < 0) {
        char value[8];
        atomic_store(&trace, xplat_getenv("BRO_XAPI_TRACE", value, sizeof value) == 0 && value[0] == '1');
    }
    if (atomic_load(&trace) == 1 && atomic_fetch_add(&lines, 1) < 600)
        fprintf(stderr, "[xapi-trace] from %08X args %u: %08X %08X %08X %08X %08X -> eax %08X\n",
                MEM32(g_esp), arg_count, arg_count > 0 ? arg(0) : 0, arg_count > 1 ? arg(1) : 0,
                arg_count > 2 ? arg(2) : 0, arg_count > 3 ? arg(3) : 0, arg_count > 4 ? arg(4) : 0, eax);
    g_eax = eax;
    g_esp += 4u + 4u * arg_count;
}

/* Guest memory a request may touch: what the kernel's bridge_va_mapped (kernel_bridge.c) accepts, so a buffer is
 * refused here exactly when NtReadFile would answer STATUS_ACCESS_VIOLATION. Main RAM from 0x1000 up, and the
 * 64 MB contiguous window at 0x80000000 (XBOX_CONTIG_BASE / _SIZE in kernel.h), where the game's file device keeps
 * its read buffers (FileDeviceXapi_Issue reads global.cod into 0x81001000). 2026-12-07: the first version took only
 * main RAM, so every such read failed and no level loaded with BRO_XAPI_FILES on (BRO_XAPI_TRACE run ln6t). */
#define GUEST_CONTIG_BASE 0x80000000u
#define GUEST_CONTIG_SIZE (64u * 1024u * 1024u)

static int guest_ok(uint32_t va, uint32_t bytes)
{
    const uint64_t end = (uint64_t)va + bytes;

    if (va < 0x1000u)                       /* page zero is unmapped on purpose (NULL included) */
        return 0;
    if (end <= (uint64_t)xbox_GetMappedSize())
        return 1;
    return va >= GUEST_CONTIG_BASE && end <= (uint64_t)GUEST_CONTIG_BASE + GUEST_CONTIG_SIZE;
}

static void *guest_ptr(uint32_t va)
{
    return (void *)XBOX_PTR(va);
}

/* A NUL-ended ANSI string from guest memory (cut at cap - 1). -1 for a null or unmapped pointer. */
static int guest_cstr(uint32_t va, char *out, size_t cap)
{
    size_t i;

    if (!va || !guest_ok(va, 1))
        return -1;
    for (i = 0; i + 1 < cap && guest_ok(va + (uint32_t)i, 1); i++) {
        out[i] = (char)MEM8(va + (uint32_t)i);
        if (!out[i])
            return (int)i;
    }
    out[i] = '\0';
    return (int)i;
}

/* A NUL-ended UTF-16 string from guest memory, at most cap - 1 characters; how many. */
static size_t guest_wstr(uint32_t va, uint16_t *out, size_t cap)
{
    size_t i;

    for (i = 0; i + 1 < cap && guest_ok(va + 2u * (uint32_t)i, 2); i++) {
        out[i] = MEM16(va + 2u * (uint32_t)i);
        if (!out[i])
            return i;
    }
    out[i] = 0;
    return i;
}

static void put32(uint32_t va, uint32_t value)
{
    if (guest_ok(va, 4))
        MEM32(va) = value;
}

/* SetLastError 0x001E7CAC's own steps: the TLS array at fs:[4], this module's slot (_tls_index), +8. GetLastError
 * 0x001E7C84 reads the same word, so the game sees what is written here. */
static void set_last_error(uint32_t code)
{
    uint32_t tls_array, block;

    if (!XBOX_FS_BASE)
        return;
    tls_array = MEM32(XBOX_FS_BASE + 4u);
    if (!tls_array)
        return;
    block = MEM32(tls_array + 4u * MEM32(XAPI_TLS_INDEX));
    if (block && guest_ok(block + XAPI_LAST_ERROR_OFFSET, 4))
        MEM32(block + XAPI_LAST_ERROR_OFFSET) = code;
}

/* XapiSetLastNTError 0x001E7CDA: the status's DOS error, set and returned. */
static uint32_t set_last_status(uint32_t status)
{
    uint32_t code = bro_xapi_dos_error(status);

    set_last_error(code);
    return code;
}

/* Calls the game's stdcall function at `address` with its arguments on the guest stack (as bro_media.c's
 * call_game does); returns what it leaves in eax. The frame register is put back afterwards. */
static uint32_t call_guest(uint32_t address, int count, const uint32_t *args)
{
    recomp_func_t fn = recomp_lookup(address);
    uint32_t esp = g_esp, ebp = g_ebp, eax;
    int i;

    if (!fn)
        return 0;
    for (i = count - 1; i >= 0; i--) {
        g_esp -= 4u;
        MEM32(g_esp) = args[i];
    }
    g_esp -= 4u;
    MEM32(g_esp) = address;             /* a return address; only the callee's ret reads it */
    fn();
    eax = g_eax;
    g_esp = esp;
    g_ebp = ebp;
    return eax;
}

/* An overlapped request's event: set, as the kernel bridge sets it for every request that names one. */
static void signal_event(uint32_t event)
{
    if (event)
        (void)call_guest(XAPI_SET_EVENT, 1, &event);
}

/* ---- host file primitives (the only platform-specific code) ------------------------------------------------------- */

static int host_seek(FILE *fp, uint64_t pos)
{
#if defined(_WIN32)
    return _fseeki64(fp, (__int64)pos, SEEK_SET);
#else
    return fseeko(fp, (off_t)pos, SEEK_SET);
#endif
}

static int host_size(FILE *fp, uint64_t *size)
{
#if defined(_WIN32)
    __int64 end;
    if (_fseeki64(fp, 0, SEEK_END) != 0 || (end = _ftelli64(fp)) < 0)
        return -1;
#else
    off_t end;
    if (fseeko(fp, 0, SEEK_END) != 0 || (end = ftello(fp)) < 0)
        return -1;
#endif
    *size = (uint64_t)end;
    return 0;
}

static int host_truncate(FILE *fp, uint64_t size)
{
    if (fflush(fp) != 0)
        return -1;
#if defined(_WIN32)
    return _chsize_s(_fileno(fp), (__int64)size) == 0 ? 0 : -1;
#else
    return ftruncate(fileno(fp), (off_t)size);
#endif
}

static int host_flush(FILE *fp)
{
    if (fflush(fp) != 0)
        return -1;
#if defined(_WIN32)
    return _commit(_fileno(fp));
#else
    return fsync(fileno(fp));
#endif
}

/* Free and total bytes of the volume holding `dir`. */
static int host_free_space(const char *dir, uint64_t *avail, uint64_t *total)
{
#if defined(_WIN32)
    wchar_t wide[HOST_PATH_MAX];
    ULARGE_INTEGER caller, all, free_all;

    if (MultiByteToWideChar(CP_UTF8, 0, dir, -1, wide, HOST_PATH_MAX) <= 0)
        return -1;
    if (!GetDiskFreeSpaceExW(wide, &caller, &all, &free_all))
        return -1;
    *avail = caller.QuadPart;
    *total = all.QuadPart;
    return 0;
#else
    struct statvfs vfs;

    if (statvfs(dir, &vfs) != 0)
        return -1;
    *avail = (uint64_t)vfs.f_bavail * (uint64_t)vfs.f_frsize;
    *total = (uint64_t)vfs.f_blocks * (uint64_t)vfs.f_frsize;
    return 0;
#endif
}

/* The guest path through the kernel's own map (kernel_path.c), as UTF-8. */
static int host_path(const char *guest, char *out, size_t cap)
{
#if defined(_WIN32)
    wchar_t wide[HOST_PATH_MAX];

    if (!xbox_translate_path(guest, wide, HOST_PATH_MAX))
        return 0;
    return WideCharToMultiByte(CP_UTF8, 0, wide, -1, out, (int)cap, NULL, NULL) > 0;
#else
    return xbox_translate_path(guest, out, (uint32_t)cap) != 0;
#endif
}

static int is_separator(char c)
{
    return c == '/' || c == '\\';
}

/* 1 when the folder holding host_path exists (kernel_file.c's xbox_host_parent_exists: ENOENT for a missing file is
 * ERROR_FILE_NOT_FOUND, for a missing folder ERROR_PATH_NOT_FOUND, and a title may branch on which). */
static int parent_exists(const char *host)
{
    char dir[HOST_PATH_MAX];
    size_t n = strlen(host);
    xplat_stat_t st;

    while (n > 0 && !is_separator(host[n - 1]))
        n--;
    while (n > 1 && is_separator(host[n - 1]))
        n--;
    if (n == 0 || n >= sizeof dir)
        return 0;
    memcpy(dir, host, n);
    dir[n] = '\0';
    return xplat_stat(dir, &st) == 0 && st.is_dir;
}

/* An errno from an open, folder or delete call as the status the port's kernel gives (kernel_file.c errno_to_status,
 * with the missing-folder split), plus disk full. */
static uint32_t status_from_errno(int e, const char *host)
{
    switch (e) {
    case ENOENT:
        return parent_exists(host) ? XB_STATUS_OBJECT_NAME_NOT_FOUND : XB_STATUS_OBJECT_PATH_NOT_FOUND;
    case ENOTDIR:
        return XB_STATUS_OBJECT_PATH_NOT_FOUND;
    case EACCES:
    case EPERM:
        return XB_STATUS_ACCESS_DENIED;
    case EEXIST:
        return XB_STATUS_OBJECT_NAME_COLLISION;
    case ENOMEM:
        return XB_STATUS_NO_MEMORY;
    case ENOSPC:
        return XB_STATUS_DISK_FULL;
    case EISDIR:
        return XB_STATUS_FILE_IS_A_DIRECTORY;
    case ENOTEMPTY:
        return XB_STATUS_DIRECTORY_NOT_EMPTY;
    default:
        return XB_STATUS_UNSUCCESSFUL;
    }
}

/* FILETIME (100 ns since 1601) of a modification time, in whole seconds as kernel_file.c's unix_to_filetime. */
static uint64_t filetime_of(int64_t mtime_ns)
{
    int64_t seconds = mtime_ns / 1000000000;

    if (mtime_ns < 0 && mtime_ns % 1000000000)
        seconds--;
    return 116444736000000000ull + (uint64_t)(seconds * 10000000);
}

/* ---- the handle table ---------------------------------------------------------------------------------------------- */

#define HANDLE_TAG       0x46000000u        /* 'F'; the kernel bridge's tokens are 0x48xxxxxx */
#define HANDLE_TAG_MASK  0xFF000000u
#define SLOT_BITS        12u
#define SLOT_COUNT       (1u << SLOT_BITS)  /* slot 0 unused */
#define GEN_MASK         0xFFFu

enum handle_kind { KIND_FREE = 0, KIND_FILE, KIND_DIRECTORY, KIND_SEARCH, KIND_SAVE_SEARCH };

struct native_handle {
    enum handle_kind kind;
    uint32_t gen;
    atomic_int busy;            /* this handle's I/O lock */
    FILE *fp;                   /* KIND_FILE: unbuffered */
    uint64_t pos;               /* the file pointer, kept here: every request seeks to it first */
    uint32_t access, share;
    int async;                  /* opened with FILE_FLAG_OVERLAPPED (RECOMP_ASYNC_IO's "asynchronous handle") */
    int delete_on_close;
    int overwrite_pending;      /* FATX overwrite not done yet (see settle_overwrite) */
    int append;                 /* FILE_APPEND_DATA asked for: writes go to the end (kernel_file.c's O_APPEND) */
    char *path;                 /* host path, UTF-8 */
    xplat_dir *dir;             /* KIND_SEARCH / KIND_SAVE_SEARCH */
    char pattern[PATTERN_MAX];  /* empty: everything */
    int ended;                  /* the search has answered "no more files" */
    char root[264];             /* KIND_SAVE_SEARCH: the guest root ("U:\") */
    uint32_t root_len;
};

static struct native_handle s_handles[SLOT_COUNT];
static atomic_int s_table_lock;

static void spin_lock(atomic_int *lock)
{
    int spins = 0, expected = 0;

    while (!atomic_compare_exchange_weak(lock, &expected, 1)) {
        expected = 0;
        if (++spins > 64)
            xplat_sleep_ns(20000);  /* another thread is in a disk call: don't burn the core waiting */
    }
}

static void spin_unlock(atomic_int *lock)
{
    atomic_store(lock, 0);
}

static int is_native(uint32_t token)
{
    return (token & HANDLE_TAG_MASK) == HANDLE_TAG;
}

/* A free slot set up as `kind`, its token in *token; NULL when all 4095 are in use. */
static struct native_handle *handle_new(enum handle_kind kind, uint32_t *token)
{
    uint32_t i;

    spin_lock(&s_table_lock);
    for (i = 1; i < SLOT_COUNT; i++) {
        struct native_handle *h = &s_handles[i];
        if (h->kind == KIND_FREE) {
            uint32_t gen = (h->gen + 1u) & GEN_MASK;
            memset(h, 0, sizeof *h);
            h->gen = gen;
            h->kind = kind;
            *token = HANDLE_TAG | (gen << SLOT_BITS) | i;
            spin_unlock(&s_table_lock);
            return h;
        }
    }
    spin_unlock(&s_table_lock);
    fprintf(stderr, "[xapi-files] handle table full (%u open)\n", SLOT_COUNT - 1u);
    return NULL;
}

/* The handle a token names, if it is still open and of one of `kinds` (a bit per enum handle_kind). */
static struct native_handle *handle_get(uint32_t token, unsigned kinds)
{
    uint32_t slot = token & (SLOT_COUNT - 1u), gen = (token >> SLOT_BITS) & GEN_MASK;
    struct native_handle *h = NULL;

    if (!is_native(token) || slot == 0)
        return NULL;
    spin_lock(&s_table_lock);
    if (s_handles[slot].kind != KIND_FREE && s_handles[slot].gen == gen
            && (kinds & (1u << s_handles[slot].kind)))
        h = &s_handles[slot];
    spin_unlock(&s_table_lock);
    return h;
}

#define KINDS_FILE    (1u << KIND_FILE)
#define KINDS_OPEN    ((1u << KIND_FILE) | (1u << KIND_DIRECTORY))
#define KINDS_SEARCH  ((1u << KIND_SEARCH) | (1u << KIND_SAVE_SEARCH))
#define KINDS_ANY     (KINDS_OPEN | KINDS_SEARCH)

static void handle_free(struct native_handle *h)
{
    free(h->path);
    h->path = NULL;
    spin_lock(&s_table_lock);
    h->kind = KIND_FREE;
    spin_unlock(&s_table_lock);
}

/* ---- share access (NT's IoCheckShareAccess between this layer's open files) --------------------------------------- */

static int wants_read(uint32_t access)
{
    return (access & (XB_GENERIC_READ | XB_GENERIC_ALL | XB_FILE_READ_DATA | XB_FILE_EXECUTE)) != 0;
}

static int wants_write(uint32_t access)
{
    return (access & (XB_GENERIC_WRITE | XB_GENERIC_ALL | XB_FILE_WRITE_DATA | XB_FILE_APPEND_DATA)) != 0;
}

static int wants_delete(uint32_t access)
{
    return (access & (XB_DELETE_ACCESS | XB_GENERIC_ALL)) != 0;
}

static int same_host_path(const char *a, const char *b)
{
#if defined(_WIN32)
    for (; *a && *b; a++, b++) {        /* NTFS ignores case; ASCII is enough for the game's names */
        char x = (char)((*a >= 'A' && *a <= 'Z') ? *a + 32 : *a);
        char y = (char)((*b >= 'A' && *b <= 'Z') ? *b + 32 : *b);
        if (x != y && !(is_separator(x) && is_separator(y)))
            return 0;
    }
    return *a == *b;
#else
    return strcmp(a, b) == 0;
#endif
}

/* 1 when an open with `access` and `share` on `host` agrees with every open file of this layer on the same file.
 * The console's I/O manager checks this (STATUS_SHARING_VIOLATION); the port's Win32 backend got it from Windows; the
 * POSIX backend never checked. The table lock is held. */
static int share_allows(const char *host, uint32_t access, uint32_t share)
{
    uint32_t i;

    for (i = 1; i < SLOT_COUNT; i++) {
        const struct native_handle *o = &s_handles[i];
        if (o->kind != KIND_FILE || !o->path || !same_host_path(o->path, host))
            continue;
        if ((wants_read(access) && !(o->share & XB_FILE_SHARE_READ))
                || (wants_write(access) && !(o->share & XB_FILE_SHARE_WRITE))
                || (wants_delete(access) && !(o->share & XB_FILE_SHARE_DELETE))
                || (wants_read(o->access) && !(share & XB_FILE_SHARE_READ))
                || (wants_write(o->access) && !(share & XB_FILE_SHARE_WRITE))
                || (wants_delete(o->access) && !(share & XB_FILE_SHARE_DELETE)))
            return 0;
    }
    return 1;
}

/* ---- file requests ------------------------------------------------------------------------------------------------- */

/* FATX overwrite, as kernel_file.c keeps it. An overwrite open (CREATE_ALWAYS, TRUNCATE_EXISTING) of a non-empty
 * file sets its size to 0 on FATX, which keeps no valid-data length: growing it again with SetEndOfFile, without a
 * write, brings back the bytes already on disk. So the size goes to 0 only when the handle is first used for
 * something else (read, write, size query, close); if the first thing is SetEndOfFile, that size is set directly and
 * the bytes below it stay. FileXapi_Open 0x000CBA40 (CREATE_ALWAYS, SetFilePointerEx to the size, SetEndOfFile) is
 * that case. */
static void settle_overwrite(struct native_handle *h)
{
    if (h->overwrite_pending) {
        h->overwrite_pending = 0;
        if (h->fp)
            (void)host_truncate(h->fp, 0);
    }
}

/* NtReadFile's part: up to `length` bytes into guest memory at `buffer` from *offset (NULL: the file pointer); the
 * file pointer ends after what was read. A status, and the bytes read in *information. */
static uint32_t file_read(struct native_handle *h, uint32_t buffer, uint32_t length, const uint64_t *offset,
                          uint32_t *information)
{
    size_t got;
    uint32_t status = XB_STATUS_SUCCESS;

    *information = 0;
    if (!h->fp)
        return XB_STATUS_INVALID_DEVICE_REQUEST;   /* a folder opened with FILE_FLAG_BACKUP_SEMANTICS */
    if (length && !guest_ok(buffer, length))
        return 0xC0000005u;                     /* STATUS_ACCESS_VIOLATION, as bridge_buf_ok answers */
    spin_lock(&h->busy);
    settle_overwrite(h);
    if (offset)
        h->pos = *offset;
    if (host_seek(h->fp, h->pos) != 0) {
        spin_unlock(&h->busy);
        return XB_STATUS_UNSUCCESSFUL;
    }
    got = length ? fread(guest_ptr(buffer), 1, length, h->fp) : 0;
    if (got < length && ferror(h->fp)) {
        clearerr(h->fp);
        status = got ? XB_STATUS_SUCCESS : XB_STATUS_UNSUCCESSFUL;
    } else if (got == 0 && length > 0) {
        status = XB_STATUS_END_OF_FILE;            /* at or past the end: the console's and the port's answer */
    }
    clearerr(h->fp);
    h->pos += got;
    spin_unlock(&h->busy);
    *information = (uint32_t)got;
    return status;
}

/* NtWriteFile's part. */
static uint32_t file_write(struct native_handle *h, uint32_t buffer, uint32_t length, const uint64_t *offset,
                           uint32_t *information)
{
    size_t put;
    uint32_t status = XB_STATUS_SUCCESS;

    *information = 0;
    if (!h->fp)
        return XB_STATUS_INVALID_DEVICE_REQUEST;
    if (length && !guest_ok(buffer, length))
        return 0xC0000005u;
    spin_lock(&h->busy);
    settle_overwrite(h);
    if (h->append) {
        uint64_t end;
        if (host_size(h->fp, &end) == 0)
            h->pos = end;
    } else if (offset) {
        h->pos = *offset;
    }
    if (host_seek(h->fp, h->pos) != 0) {
        spin_unlock(&h->busy);
        return XB_STATUS_UNSUCCESSFUL;
    }
    errno = 0;
    put = length ? fwrite(guest_ptr(buffer), 1, length, h->fp) : 0;
    if (put < length && ferror(h->fp)) {
        int e = errno;
        clearerr(h->fp);
        if (!put)
            status = e == ENOSPC ? XB_STATUS_DISK_FULL : XB_STATUS_UNSUCCESSFUL;
    }
    h->pos += put;
    spin_unlock(&h->busy);
    *information = (uint32_t)put;
    return status;
}

static uint32_t file_size(struct native_handle *h, uint64_t *size)
{
    uint32_t status = XB_STATUS_SUCCESS;

    *size = 0;
    if (!h->fp) {
        return XB_STATUS_SUCCESS;                   /* a folder: 0, as FATX reports */
    }
    spin_lock(&h->busy);
    settle_overwrite(h);
    if (host_size(h->fp, size) != 0)
        status = XB_STATUS_UNSUCCESSFUL;
    spin_unlock(&h->busy);
    return status;
}

/* The status an overlapped request answers: unless RECOMP_ASYNC_IO=0, a request on a handle opened with
 * FILE_FLAG_OVERLAPPED answers STATUS_PENDING even though it is done (kernel_bridge.c's bridge_NtReadFile), so code
 * written for the console takes its "in flight" branch; the OVERLAPPED already holds the result. */
static uint32_t answer(const struct native_handle *h, uint32_t status)
{
    if (async_contract_on() && h->async && !(status & 0x80000000u))
        return XB_STATUS_PENDING;
    return status;
}

/* ---- CreateFileA 0x001E7D56 ---------------------------------------------------------------------------------------- */

/* CreateFileA(name, access, share, security, disposition, flags_and_attributes, template) -> handle or -1.
 * The lifted function: disposition to NtCreateFile's (1 FILE_CREATE, 2 FILE_OVERWRITE_IF, 3 FILE_OPEN, 4 FILE_OPEN_IF,
 * 5 FILE_OVERWRITE only with GENERIC_WRITE, anything else STATUS_INVALID_PARAMETER); without
 * FILE_FLAG_BACKUP_SEMANTICS a folder is refused (STATUS_FILE_IS_A_DIRECTORY, which it turns into
 * ERROR_PATH_NOT_FOUND when the name ends in '\', else ERROR_ACCESS_DENIED); STATUS_OBJECT_NAME_COLLISION becomes
 * ERROR_FILE_EXISTS. On success the last error is ERROR_ALREADY_EXISTS for CREATE_ALWAYS that overwrote and
 * OPEN_ALWAYS that opened, else 0. */
void bro_xapi_create_file_a(void)
{
    char guest[GUEST_PATH_MAX], host[HOST_PATH_MAX];
    const uint32_t access = arg(1), share = arg(2), disposition = arg(4), flags = arg(5);
    struct native_handle *h;
    uint32_t token = 0, info = XB_FILE_OPENED, status = XB_STATUS_SUCCESS;
    xplat_stat_t st;
    int exists, len, ends_in_slash, created = 0, truncate_now = 0;
    FILE *fp = NULL;

    if (!native_on()) {
        sub_001E7D56_lifted();
        return;
    }
    if (disposition < XB_CREATE_NEW || disposition > XB_TRUNCATE_EXISTING
            || (disposition == XB_TRUNCATE_EXISTING && !(access & XB_GENERIC_WRITE))
            || (len = guest_cstr(arg(0), guest, sizeof guest)) < 0) {
        set_last_status(XB_STATUS_INVALID_PARAMETER);
        finish(XB_INVALID_HANDLE, 7);
        return;
    }
    ends_in_slash = len > 0 && guest[len - 1] == '\\';
    if (!host_path(guest, host, sizeof host)) {
        set_last_status(XB_STATUS_OBJECT_PATH_NOT_FOUND);
        finish(XB_INVALID_HANDLE, 7);
        return;
    }
    exists = xplat_stat(host, &st) == 0;

    /* A folder: a handle only with FILE_FLAG_BACKUP_SEMANTICS (XapiTouchDirectoryTimestamp's use). */
    if (exists && st.is_dir) {
        if (!(flags & XB_FILE_FLAG_BACKUP_SEMANTICS) || disposition == XB_CREATE_ALWAYS || disposition == XB_TRUNCATE_EXISTING) {
            set_last_error(ends_in_slash ? XB_ERROR_PATH_NOT_FOUND : XB_ERROR_ACCESS_DENIED);
            finish(XB_INVALID_HANDLE, 7);
            return;
        }
        if (disposition == XB_CREATE_NEW) {
            set_last_error(XB_ERROR_FILE_EXISTS);
            finish(XB_INVALID_HANDLE, 7);
            return;
        }
        if (!(h = handle_new(KIND_DIRECTORY, &token)) || !(h->path = malloc(strlen(host) + 1))) {
            if (h)
                handle_free(h);
            set_last_status(XB_STATUS_INSUFFICIENT_RESOURCES);
            finish(XB_INVALID_HANDLE, 7);
            return;
        }
        strcpy(h->path, host);
        h->access = access;
        h->share = share;
        h->delete_on_close = (flags & XB_FILE_FLAG_DELETE_ON_CLOSE) != 0;
        set_last_error(disposition == XB_OPEN_ALWAYS ? XB_ERROR_ALREADY_EXISTS : XB_ERROR_SUCCESS);
        finish(token, 7);
        return;
    }

    switch (disposition) {
    case XB_CREATE_NEW:
        if (exists)
            status = XB_STATUS_OBJECT_NAME_COLLISION;
        else
            created = 1;
        break;
    case XB_CREATE_ALWAYS:
        if (exists) {
            info = XB_FILE_OVERWRITTEN;
            truncate_now = 1;
        } else {
            created = 1;
        }
        break;
    case XB_OPEN_EXISTING:
        if (!exists)
            status = parent_exists(host) ? XB_STATUS_OBJECT_NAME_NOT_FOUND : XB_STATUS_OBJECT_PATH_NOT_FOUND;
        break;
    case XB_OPEN_ALWAYS:
        if (!exists)
            created = 1;
        break;
    default:    /* TRUNCATE_EXISTING */
        if (!exists)
            status = parent_exists(host) ? XB_STATUS_OBJECT_NAME_NOT_FOUND : XB_STATUS_OBJECT_PATH_NOT_FOUND;
        else {
            info = XB_FILE_OVERWRITTEN;
            truncate_now = 1;
        }
        break;
    }
    if (created)
        info = XB_FILE_CREATED;

    /* Share access before anything touches the file, as the console's I/O manager checks it. */
    if (!status) {
        spin_lock(&s_table_lock);
        if (!share_allows(host, access, share))
            status = XB_STATUS_SHARING_VIOLATION;
        spin_unlock(&s_table_lock);
    }

    if (!status) {
        /* The host open. A new file, or an overwrite of an empty one: "w+b". An existing file: "r+b" if anything
         * may write (an overwrite of a non-empty file keeps its bytes until settle_overwrite), else "rb". */
        if (created || (truncate_now && exists && st.size == 0))
            fp = xplat_fopen(host, "w+b");
        else
            fp = xplat_fopen(host, (wants_write(access) || truncate_now) ? "r+b" : "rb");
        if (!fp)
            status = status_from_errno(errno, host);
    }
    if (status) {
        /* CreateFileA's own corrections of XapiSetLastNTError */
        if (status == XB_STATUS_OBJECT_NAME_COLLISION)
            set_last_error(XB_ERROR_FILE_EXISTS);
        else if (status == XB_STATUS_FILE_IS_A_DIRECTORY)
            set_last_error(ends_in_slash ? XB_ERROR_PATH_NOT_FOUND : XB_ERROR_ACCESS_DENIED);
        else
            set_last_status(status);
        finish(XB_INVALID_HANDLE, 7);
        return;
    }
    setvbuf(fp, NULL, _IONBF, 0);       /* no second buffer: another handle on the file sees a write at once */

    if (!(h = handle_new(KIND_FILE, &token)) || !(h->path = malloc(strlen(host) + 1))) {
        if (h)
            handle_free(h);
        fclose(fp);
        set_last_status(XB_STATUS_INSUFFICIENT_RESOURCES);
        finish(XB_INVALID_HANDLE, 7);
        return;
    }
    strcpy(h->path, host);
    h->fp = fp;
    h->access = access;
    h->share = share;
    h->async = (flags & XB_FILE_FLAG_OVERLAPPED) != 0;
    h->delete_on_close = (flags & XB_FILE_FLAG_DELETE_ON_CLOSE) != 0;
    h->append = (access & XB_FILE_APPEND_DATA) != 0;
    h->overwrite_pending = truncate_now && exists && st.size > 0;

    set_last_error(((disposition == XB_CREATE_ALWAYS && info == XB_FILE_OVERWRITTEN)
                    || (disposition == XB_OPEN_ALWAYS && info == XB_FILE_OPENED)) ? XB_ERROR_ALREADY_EXISTS : XB_ERROR_SUCCESS);
    finish(token, 7);
}

/* ---- ReadFile / WriteFile 0x001E7F2A / 0x001E8017 ------------------------------------------------------------------ */

/* ReadFile(h, buffer, bytes, *read, *overlapped) -> BOOL; WriteFile the same. The lifted functions:
 *  - *read = 0 first (when given).
 *  - With an OVERLAPPED: the request at its Offset/OffsetHigh, its event set; Internal/InternalHigh get the status
 *    and the count. A success that isn't pending: TRUE, *read = InternalHigh. ReadFile at the end
 *    (STATUS_END_OF_FILE): *read = 0, FALSE, ERROR_HANDLE_EOF. Pending (async_contract_on) or an error: FALSE with its
 *    error (ERROR_IO_PENDING). WriteFile counts a warning status as success.
 *  - Without: at the file pointer. Success: TRUE, *read = the count. ReadFile at the end: TRUE with 0 (the console's
 *    synchronous end-of-file). A warning still stores the count; any failure: FALSE with its error. */
static void read_or_write(int writing)
{
    const uint32_t token = arg(0), buffer = arg(1), length = arg(2), done = arg(3), ov = arg(4);
    struct native_handle *h = handle_get(token, KINDS_OPEN);
    uint32_t status, info;

    if (done)
        put32(done, 0);
    if (!h) {
        set_last_status(XB_STATUS_INVALID_HANDLE);
        finish(0, 5);
        return;
    }
    if (ov && guest_ok(ov, 20)) {
        uint64_t offset = (uint64_t)MEM32(ov + OV_OFFSET) | ((uint64_t)MEM32(ov + OV_OFFSET_HIGH) << 32);
        MEM32(ov + OV_INTERNAL) = XB_STATUS_PENDING;
        status = writing ? file_write(h, buffer, length, &offset, &info) : file_read(h, buffer, length, &offset, &info);
        MEM32(ov + OV_INTERNAL) = status;
        MEM32(ov + OV_INTERNAL_HIGH) = info;
        signal_event(MEM32(ov + OV_EVENT));
        if (!writing)
            status = answer(h, status);    /* reads only, as bridge_NtReadFile (NtWriteFile never answered PENDING) */
        if (status != XB_STATUS_PENDING
                && (writing ? (status & 0xC0000000u) != 0xC0000000u : !(status & 0x80000000u))) {
            if (done)
                put32(done, MEM32(ov + OV_INTERNAL_HIGH));
            finish(1, 5);
            return;
        }
        if (!writing && status == XB_STATUS_END_OF_FILE && done)
            put32(done, 0);
        set_last_status(status);
        finish(0, 5);
        return;
    }

    status = writing ? file_write(h, buffer, length, NULL, &info) : file_read(h, buffer, length, NULL, &info);
    if (!(status & 0x80000000u)) {
        if (done)
            put32(done, info);
        finish(1, 5);
        return;
    }
    if (!writing && status == XB_STATUS_END_OF_FILE) {
        if (done)
            put32(done, 0);
        finish(1, 5);
        return;
    }
    if ((status & 0xC0000000u) == 0x80000000u && done)
        put32(done, info);
    set_last_status(status);
    finish(0, 5);
}

void bro_xapi_read_file(void)
{
    if (!native_on() || !is_native(arg(0))) {
        sub_001E7F2A_lifted();
        return;
    }
    read_or_write(0);
}

void bro_xapi_write_file(void)
{
    if (!native_on() || !is_native(arg(0))) {
        sub_001E8017_lifted();
        return;
    }
    read_or_write(1);
}

/* ---- ReadFileEx / WriteFileEx 0x001E8398 / 0x001E83E9 -------------------------------------------------------------- */

/* ReadFileEx(h, buffer, bytes, *overlapped, completion) -> BOOL. The lifted function hands NtReadFile the kernel's
 * NtUserIoApcDispatcher as the APC, the completion routine as its context and the OVERLAPPED as the status block; an
 * error status ((status & 0xC0000000) == 0xC0000000) is FALSE with its error, anything else TRUE. Here the request is
 * done, the OVERLAPPED filled, and on success the same APC goes into the kernel's queue, so the completion runs
 * where it ran before: at the thread's next alertable wait, or at frame end (ngl_frame_clock.c), because BRO defers
 * file APCs (main.c, xbox_SetDeferredIoApc). The game's file device (FileDevice_IssueIo, completion 0x000CBB50)
 * marks itself "read pending" only after ReadFileEx returns, which is why it must not run inline.
 *
 * One difference from the port's kernel, on purpose: a request that fails at once (end of file, a bad buffer)
 * queues no completion. The console queues none; the kernel bridge queued one anyway (bridge_complete_file_io runs
 * whatever the status). The game reads inside the size GetFileSize gave it, so it never sees either case. */
static void read_or_write_ex(int writing)
{
    const uint32_t token = arg(0), buffer = arg(1), length = arg(2), ov = arg(3), completion = arg(4);
    struct native_handle *h = handle_get(token, KINDS_OPEN);
    uint32_t status, info;
    uint64_t offset;

    if (!h || !guest_ok(ov, 20)) {
        set_last_status(h ? XB_STATUS_INVALID_PARAMETER : XB_STATUS_INVALID_HANDLE);
        finish(0, 5);
        return;
    }
    offset = (uint64_t)MEM32(ov + OV_OFFSET) | ((uint64_t)MEM32(ov + OV_OFFSET_HIGH) << 32);
    status = writing ? file_write(h, buffer, length, &offset, &info) : file_read(h, buffer, length, &offset, &info);
    MEM32(ov + OV_INTERNAL) = status;
    MEM32(ov + OV_INTERNAL_HIGH) = info;
    if ((status & 0xC0000000u) == 0xC0000000u) {
        set_last_status(status);
        finish(0, 5);
        return;
    }
    xbox_QueueIoApc(MEM32(THUNK_IO_APC_DISPATCHER), completion, ov);
    finish(1, 5);
}

void bro_xapi_read_file_ex(void)
{
    if (!native_on() || !is_native(arg(0))) {
        sub_001E8398_lifted();
        return;
    }
    read_or_write_ex(0);
}

void bro_xapi_write_file_ex(void)
{
    if (!native_on() || !is_native(arg(0))) {
        sub_001E83E9_lifted();
        return;
    }
    read_or_write_ex(1);
}

/* ---- GetOverlappedResult 0x001E7CF1, CancelIo 0x001E86F2 ----------------------------------------------------------- */

/* GetOverlappedResult(h, *overlapped, *transferred, wait) -> BOOL. Every request of this layer is final when its call
 * returns, so Internal is never STATUS_PENDING for a native handle: *transferred = InternalHigh, then FALSE with the
 * error for a failure status, else TRUE (the lifted function's own tail). Internal still PENDING (the game set it
 * itself) with an event: the lifted function, which waits on the event. Without one it would wait on the file
 * handle, which nothing will signal: ERROR_IO_INCOMPLETE instead of a hang. */
void bro_xapi_get_overlapped_result(void)
{
    const uint32_t ov = arg(1), transferred = arg(2);
    uint32_t status;

    if (!native_on() || !is_native(arg(0)) || !guest_ok(ov, 20)
            || (MEM32(ov + OV_INTERNAL) == XB_STATUS_PENDING && MEM32(ov + OV_EVENT))) {
        sub_001E7CF1_lifted();
        return;
    }
    status = MEM32(ov + OV_INTERNAL);
    if (status == XB_STATUS_PENDING) {
        set_last_error(XB_ERROR_IO_INCOMPLETE);
        finish(0, 4);
        return;
    }
    put32(transferred, MEM32(ov + OV_INTERNAL_HIGH));
    if ((int32_t)status < 0) {
        set_last_status(status);
        finish(0, 4);
        return;
    }
    finish(1, 4);
}

/* CancelIo(h) -> BOOL: nothing of this layer's is ever in flight; a completion already queued still runs, as with
 * the port's kernel (whose requests were all done too). */
void bro_xapi_cancel_io(void)
{
    if (!native_on() || !is_native(arg(0))) {
        sub_001E86F2_lifted();
        return;
    }
    if (!handle_get(arg(0), KINDS_OPEN)) {
        set_last_status(XB_STATUS_INVALID_HANDLE);
        finish(0, 1);
        return;
    }
    finish(1, 1);
}

/* ---- SetFilePointer 0x001E8171, SetFilePointerEx 0x001E826B -------------------------------------------------------- */

/* The new position for `method` (0 FILE_BEGIN, 2 FILE_END, any other value FILE_CURRENT, as the lifted code's
 * dec/dec chain makes it). FILE_END asks for the size, which settles a pending overwrite (the kernel answered that
 * query after its overwrite_settle); FILE_BEGIN and FILE_CURRENT don't. */
static uint32_t seek_target(struct native_handle *h, uint32_t method, int64_t distance, int64_t *target)
{
    if (method == 0) {
        *target = distance;
    } else if (method == 2) {
        uint64_t size;
        uint32_t status = file_size(h, &size);
        if (status)
            return status;
        *target = (int64_t)size + distance;
    } else {
        *target = (int64_t)h->pos + distance;
    }
    return XB_STATUS_SUCCESS;
}

/* SetFilePointer(h, low, *high, method) -> the new low part or 0xFFFFFFFF. As the lifted function: the distance is
 * *high:low with a high pointer, else low sign-extended; a negative result: ERROR_NEGATIVE_SEEK; without a high
 * pointer a result of 2^31 or more (its high part's low 31 bits): ERROR_INVALID_PARAMETER; neither changes *high.
 * Success: *high = the new high part, and when the low part is 0xFFFFFFFF the last error is 0 (so the caller can tell
 * it from a failure). */
void bro_xapi_set_file_pointer(void)
{
    const uint32_t token = arg(0), low = arg(1), high_va = arg(2), method = arg(3);
    struct native_handle *h;
    int64_t distance, target;
    uint32_t status, new_high;

    if (!native_on() || !is_native(token)) {
        sub_001E8171_lifted();
        return;
    }
    if (!(h = handle_get(token, KINDS_OPEN))) {
        set_last_status(XB_STATUS_INVALID_HANDLE);
        finish(XB_INVALID_HANDLE, 4);
        return;
    }
    distance = high_va && guest_ok(high_va, 4)
             ? (int64_t)(((uint64_t)MEM32(high_va) << 32) | low)
             : (int64_t)(int32_t)low;
    if ((status = seek_target(h, method, distance, &target)) != 0) {
        set_last_status(status);
        finish(XB_INVALID_HANDLE, 4);
        return;
    }
    new_high = (uint32_t)((uint64_t)target >> 32);
    if (target < 0) {
        set_last_error(XB_ERROR_NEGATIVE_SEEK);
        finish(XB_INVALID_HANDLE, 4);
        return;
    }
    if (!high_va && (new_high & 0x7FFFFFFFu)) {
        set_last_error(XB_ERROR_INVALID_PARAMETER);
        finish(XB_INVALID_HANDLE, 4);
        return;
    }
    h->pos = (uint64_t)target;
    if (high_va)
        put32(high_va, new_high);
    if ((uint32_t)target == 0xFFFFFFFFu)
        set_last_error(XB_ERROR_SUCCESS);
    finish((uint32_t)target, 4);
}

/* SetFilePointerEx(h, distance low, distance high, *new position, method) -> BOOL: the same without the 32-bit
 * checks; a negative result is ERROR_NEGATIVE_SEEK. */
void bro_xapi_set_file_pointer_ex(void)
{
    const uint32_t token = arg(0), new_va = arg(3), method = arg(4);
    struct native_handle *h;
    int64_t target;
    uint32_t status;

    if (!native_on() || !is_native(token)) {
        sub_001E826B_lifted();
        return;
    }
    if (!(h = handle_get(token, KINDS_OPEN))) {
        set_last_status(XB_STATUS_INVALID_HANDLE);
        finish(0, 5);
        return;
    }
    if ((status = seek_target(h, method, (int64_t)(((uint64_t)arg(2) << 32) | arg(1)), &target)) != 0) {
        set_last_status(status);
        finish(0, 5);
        return;
    }
    if (target < 0) {
        set_last_error(XB_ERROR_NEGATIVE_SEEK);
        finish(0, 5);
        return;
    }
    h->pos = (uint64_t)target;
    if (new_va && guest_ok(new_va, 8)) {
        MEM32(new_va) = (uint32_t)target;
        MEM32(new_va + 4u) = (uint32_t)((uint64_t)target >> 32);
    }
    finish(1, 5);
}

/* ---- GetFileSize 0x001E84E1, GetFileSizeEx 0x001E835A -------------------------------------------------------------- */

/* GetFileSizeEx(h, *size) -> BOOL (the end of file, as FileNetworkOpenInformation gives it). */
void bro_xapi_get_file_size_ex(void)
{
    const uint32_t token = arg(0), size_va = arg(1);
    struct native_handle *h;
    uint64_t size;
    uint32_t status;

    if (!native_on() || !is_native(token)) {
        sub_001E835A_lifted();
        return;
    }
    if (!(h = handle_get(token, KINDS_OPEN))) {
        set_last_status(XB_STATUS_INVALID_HANDLE);
        finish(0, 2);
        return;
    }
    if ((status = file_size(h, &size)) != 0) {
        set_last_status(status);
        finish(0, 2);
        return;
    }
    if (guest_ok(size_va, 8)) {
        MEM32(size_va) = (uint32_t)size;
        MEM32(size_va + 4u) = (uint32_t)(size >> 32);
    }
    finish(1, 2);
}

/* GetFileSize(h, *high) -> the low part, or 0xFFFFFFFF on failure (the last error from GetFileSizeEx). A size whose
 * low part is 0xFFFFFFFF sets the last error to 0. */
void bro_xapi_get_file_size(void)
{
    const uint32_t token = arg(0), high_va = arg(1);
    struct native_handle *h;
    uint64_t size;
    uint32_t status;

    if (!native_on() || !is_native(token)) {
        sub_001E84E1_lifted();
        return;
    }
    if (!(h = handle_get(token, KINDS_OPEN))) {
        set_last_status(XB_STATUS_INVALID_HANDLE);
        finish(XB_INVALID_HANDLE, 2);
        return;
    }
    if ((status = file_size(h, &size)) != 0) {
        set_last_status(status);
        finish(XB_INVALID_HANDLE, 2);
        return;
    }
    if (high_va)
        put32(high_va, (uint32_t)(size >> 32));
    if ((uint32_t)size == 0xFFFFFFFFu)
        set_last_error(XB_ERROR_SUCCESS);
    finish((uint32_t)size, 2);
}

/* ---- SetEndOfFile 0x001E80ED, FlushFileBuffers 0x001E8333 ---------------------------------------------------------- */

/* SetEndOfFile(h) -> BOOL: the file's size becomes the file pointer (FileEndOfFileInformation, then
 * FileAllocationInformation, with the position the lifted code queried first). A pending FATX overwrite ends here
 * without zeroing (settle_overwrite). */
void bro_xapi_set_end_of_file(void)
{
    const uint32_t token = arg(0);
    struct native_handle *h;
    int failed;

    if (!native_on() || !is_native(token)) {
        sub_001E80ED_lifted();
        return;
    }
    if (!(h = handle_get(token, KINDS_OPEN))) {
        set_last_status(XB_STATUS_INVALID_HANDLE);
        finish(0, 1);
        return;
    }
    if (!h->fp) {
        set_last_status(XB_STATUS_INVALID_DEVICE_REQUEST);
        finish(0, 1);
        return;
    }
    spin_lock(&h->busy);
    h->overwrite_pending = 0;
    errno = 0;
    failed = host_truncate(h->fp, h->pos) != 0;
    spin_unlock(&h->busy);
    if (failed) {
        set_last_status(errno == ENOSPC ? XB_STATUS_DISK_FULL : XB_STATUS_UNSUCCESSFUL);
        finish(0, 1);
        return;
    }
    finish(1, 1);
}

/* FlushFileBuffers(h) -> BOOL: to the disk (the kernel did fsync and answered success whatever happened). */
void bro_xapi_flush_file_buffers(void)
{
    const uint32_t token = arg(0);
    struct native_handle *h;

    if (!native_on() || !is_native(token)) {
        sub_001E8333_lifted();
        return;
    }
    if (!(h = handle_get(token, KINDS_OPEN))) {
        set_last_status(XB_STATUS_INVALID_HANDLE);
        finish(0, 1);
        return;
    }
    if (h->fp) {
        spin_lock(&h->busy);
        (void)host_flush(h->fp);
        spin_unlock(&h->busy);
    }
    finish(1, 1);
}

/* XGetFilePhysicalSortKey(h) -> the file's first cluster (FATX) or sector (disc), 0xFFFFFFFF on failure. The port's
 * kernel answers IoQueryVolumeInformation with STATUS_INVALID_PARAMETER, so the game has always had 0xFFFFFFFF and
 * ERROR_INVALID_PARAMETER here (FileXapi_GetSizeAndSortKey 0x000CBB00 only stores it); the same answer, at once. */
void bro_xapi_get_file_sort_key(void)
{
    if (!native_on() || !is_native(arg(0))) {
        sub_001E843A_lifted();
        return;
    }
    set_last_status(handle_get(arg(0), KINDS_OPEN) ? XB_STATUS_INVALID_PARAMETER : XB_STATUS_INVALID_HANDLE);
    finish(0xFFFFFFFFu, 1);
}

/* ---- CloseHandle 0x001E7B0B ----------------------------------------------------------------------------------------- */

static void close_native(struct native_handle *h)
{
    spin_lock(&h->busy);
    if (h->fp) {
        settle_overwrite(h);
        fclose(h->fp);
        h->fp = NULL;
    }
    if (h->dir) {
        xplat_closedir(h->dir);
        h->dir = NULL;
    }
    if (h->delete_on_close && h->path)
        (void)xplat_remove(h->path);
    spin_unlock(&h->busy);
    handle_free(h);
}

/* CloseHandle(h) -> BOOL. CloseHandle closes every kind of object (events, threads, kernel files), so anything that
 * isn't one of this layer's tokens goes to the lifted function (NtClose) untouched. A token of ours that is no longer
 * open: FALSE, ERROR_INVALID_HANDLE (NtClose's STATUS_INVALID_HANDLE). */
void bro_xapi_close_handle(void)
{
    const uint32_t token = arg(0);
    struct native_handle *h;

    if (!native_on() || !is_native(token)) {
        sub_001E7B0B_lifted();
        return;
    }
    if (!(h = handle_get(token, KINDS_ANY))) {
        set_last_status(XB_STATUS_INVALID_HANDLE);
        finish(0, 1);
        return;
    }
    close_native(h);
    finish(1, 1);
}

/* ---- FindFirstFileA 0x001E79AD, FindNextFileA 0x001E7ABA, XFindClose 0x001E9440 ------------------------------------- */

/* WIN32_FIND_DATAA from a folder entry, as XapiDirectoryInformationToFindData fills it from FATX's directory
 * information (attributes, three times, size high and low, the name and an empty short name; the reserved words
 * left as they were). Times: the modification time for all three, in whole seconds (the kernel gave ctime, atime and
 * mtime in whole seconds; xplat has only the last, which is the one the save menu shows). */
static void put_find_data(uint32_t va, const char *name, const xplat_stat_t *st)
{
    const uint64_t ft = filetime_of(st->mtime_ns);
    const uint64_t size = st->is_dir ? 0 : st->size;
    size_t n = strlen(name);

    if (!guest_ok(va, FIND_DATA_BYTES))
        return;
    if (n > 259)
        n = 259;
    MEM32(va + FIND_ATTRIBUTES) = st->is_dir ? XB_FILE_ATTRIBUTE_DIRECTORY : XB_FILE_ATTRIBUTE_NORMAL;
    MEM32(va + FIND_CREATION_TIME) = (uint32_t)ft;
    MEM32(va + FIND_CREATION_TIME + 4u) = (uint32_t)(ft >> 32);
    MEM32(va + FIND_ACCESS_TIME) = (uint32_t)ft;
    MEM32(va + FIND_ACCESS_TIME + 4u) = (uint32_t)(ft >> 32);
    MEM32(va + FIND_WRITE_TIME) = (uint32_t)ft;
    MEM32(va + FIND_WRITE_TIME + 4u) = (uint32_t)(ft >> 32);
    MEM32(va + FIND_SIZE_HIGH) = (uint32_t)(size >> 32);
    MEM32(va + FIND_SIZE_LOW) = (uint32_t)size;
    memcpy(guest_ptr(va + FIND_FILE_NAME), name, n);
    MEM8(va + FIND_FILE_NAME + (uint32_t)n) = 0;
    MEM8(va + FIND_ALTERNATE_NAME) = 0;
}

/* The search's next entry matching its pattern ("." and ".." never come), its name and what is there; 0 at the end.
 * The end is remembered: FindNextFileA after "no more files" says so again (the kernel restarted the listing). */
static int next_entry(struct native_handle *h, char *name, size_t cap, xplat_stat_t *st)
{
    const char *entry;
    int is_dir;

    if (h->ended || !h->dir)
        return 0;
    while ((entry = xplat_readdir(h->dir, &is_dir)) != NULL) {
        char full[HOST_PATH_MAX];
        if (!bro_xapi_name_matches(h->pattern, entry) || strlen(entry) >= cap)
            continue;
        if ((size_t)snprintf(full, sizeof full, "%s/%s", h->path, entry) >= sizeof full)
            continue;
        if (xplat_stat(full, st) != 0) {
            memset(st, 0, sizeof *st);
            st->is_dir = is_dir;
        }
        strcpy(name, entry);
        return 1;
    }
    h->ended = 1;
    return 0;
}

/* Opens a search of the guest folder `dir` (a guest path ending in '\'); a status. */
static uint32_t open_search(const char *dir, const char *pattern, enum handle_kind kind, uint32_t *token,
                            struct native_handle **out)
{
    char host[HOST_PATH_MAX];
    xplat_stat_t st;
    struct native_handle *h;
    xplat_dir *d;

    if (!host_path(dir, host, sizeof host))
        return XB_STATUS_OBJECT_PATH_NOT_FOUND;
    if (xplat_stat(host, &st) != 0)
        return parent_exists(host) ? XB_STATUS_OBJECT_NAME_NOT_FOUND : XB_STATUS_OBJECT_PATH_NOT_FOUND;
    if (!st.is_dir)
        return XB_STATUS_OBJECT_PATH_NOT_FOUND;    /* open(O_DIRECTORY) on a file: ENOTDIR */
    if (!(d = xplat_opendir(host)))
        return status_from_errno(errno, host);
    if (!(h = handle_new(kind, token)) || !(h->path = malloc(strlen(host) + 1))) {
        if (h)
            handle_free(h);
        xplat_closedir(d);
        return XB_STATUS_INSUFFICIENT_RESOURCES;
    }
    strcpy(h->path, host);
    h->dir = d;
    snprintf(h->pattern, sizeof h->pattern, "%s", pattern);
    *out = h;
    return XB_STATUS_SUCCESS;
}

/* FindFirstFileA(name, *find data) -> a search handle or -1. As the lifted function: the folder is everything up to
 * the last '\' (none, or nothing after it: ERROR_INVALID_PARAMETER); "*.*" means every name; the first match fills
 * the find data. No match: the search is closed and the error is ERROR_NO_MORE_FILES (what the port's kernel
 * answered; the console's FATX says ERROR_FILE_NOT_FOUND, and Sys_ListFiles 0x00223BF0 and the other callers only
 * test for -1). */
void bro_xapi_find_first_file_a(void)
{
    char guest[GUEST_PATH_MAX], dir[GUEST_PATH_MAX], name[260];
    const uint32_t data = arg(1);
    struct native_handle *h = NULL;
    uint32_t token = 0, status;
    xplat_stat_t st;
    int len, cut;

    if (!native_on()) {
        sub_001E79AD_lifted();
        return;
    }
    len = guest_cstr(arg(0), guest, sizeof guest);
    for (cut = len; cut > 0 && guest[cut - 1] != '\\'; cut--)
        ;
    if (len <= 0 || cut == 0 || cut == len) {
        set_last_error(XB_ERROR_INVALID_PARAMETER);
        finish(XB_INVALID_HANDLE, 2);
        return;
    }
    memcpy(dir, guest, (size_t)cut);
    dir[cut] = '\0';
    status = open_search(dir, strcmp(guest + cut, "*.*") == 0 ? "" : guest + cut, KIND_SEARCH, &token, &h);
    if (status) {
        set_last_status(status);
        finish(XB_INVALID_HANDLE, 2);
        return;
    }
    if (!next_entry(h, name, sizeof name, &st)) {
        close_native(h);
        set_last_status(XB_STATUS_NO_MORE_FILES);
        finish(XB_INVALID_HANDLE, 2);
        return;
    }
    put_find_data(data, name, &st);
    finish(token, 2);
}

/* FindNextFileA(h, *find data) -> BOOL; at the end FALSE with ERROR_NO_MORE_FILES. */
void bro_xapi_find_next_file_a(void)
{
    const uint32_t token = arg(0), data = arg(1);
    struct native_handle *h;
    char name[260];
    xplat_stat_t st;

    if (!native_on() || !is_native(token)) {
        sub_001E7ABA_lifted();
        return;
    }
    if (!(h = handle_get(token, KINDS_SEARCH))) {
        set_last_status(XB_STATUS_INVALID_HANDLE);
        finish(0, 2);
        return;
    }
    if (!next_entry(h, name, sizeof name, &st)) {
        set_last_status(XB_STATUS_NO_MORE_FILES);
        finish(0, 2);
        return;
    }
    put_find_data(data, name, &st);
    finish(1, 2);
}

/* XFindClose(h) -> BOOL, which is FindClose too. The lifted function reads a magic word at the handle (XFind*'s
 * guest blocks: 'EVBS' save searches, 'TNOC' content, 'KCIN' nicknames); a token of ours is closed whatever its kind.
 * Anything else goes to the lifted function. */
void bro_xapi_find_close(void)
{
    const uint32_t token = arg(0);
    struct native_handle *h;

    if (!native_on() || !is_native(token)) {
        sub_001E9440_lifted();
        return;
    }
    if (!(h = handle_get(token, KINDS_ANY))) {
        set_last_status(XB_STATUS_INVALID_HANDLE);
        finish(0, 1);
        return;
    }
    close_native(h);
    finish(1, 1);
}

/* ---- DeleteFileA, CreateDirectoryA, RemoveDirectoryA ---------------------------------------------------------------- */

/* The guest path argument as a host path; a status. */
static uint32_t path_arg(uint32_t va, char *host, size_t cap)
{
    char guest[GUEST_PATH_MAX];

    if (guest_cstr(va, guest, sizeof guest) < 0)
        return XB_STATUS_INVALID_PARAMETER;
    return host_path(guest, host, cap) ? XB_STATUS_SUCCESS : XB_STATUS_OBJECT_PATH_NOT_FOUND;
}

/* DeleteFileA(name) -> BOOL: NtOpenFile(DELETE, share all, not a folder) and delete-on-close in the lifted code. A
 * folder: ERROR_ACCESS_DENIED; a file open here without FILE_SHARE_DELETE: ERROR_SHARING_VIOLATION. */
void bro_xapi_delete_file_a(void)
{
    char host[HOST_PATH_MAX];
    xplat_stat_t st;
    uint32_t status;

    if (!native_on()) {
        sub_001E9E84_lifted();
        return;
    }
    if ((status = path_arg(arg(0), host, sizeof host)) == 0) {
        if (xplat_stat(host, &st) != 0)
            status = parent_exists(host) ? XB_STATUS_OBJECT_NAME_NOT_FOUND : XB_STATUS_OBJECT_PATH_NOT_FOUND;
        else if (st.is_dir)
            status = XB_STATUS_FILE_IS_A_DIRECTORY;
        else {
            spin_lock(&s_table_lock);
            if (!share_allows(host, XB_DELETE_ACCESS, XB_FILE_SHARE_READ | XB_FILE_SHARE_WRITE | XB_FILE_SHARE_DELETE))
                status = XB_STATUS_SHARING_VIOLATION;
            spin_unlock(&s_table_lock);
            if (!status && xplat_remove(host) != 0)
                status = status_from_errno(errno, host);
        }
    }
    if (status) {
        set_last_status(status);
        finish(0, 1);
        return;
    }
    finish(1, 1);
}

/* A folder as CreateDirectoryA makes it (NtCreateFile FILE_CREATE, a directory); a status. An existing folder or
 * file is STATUS_OBJECT_NAME_COLLISION (ERROR_ALREADY_EXISTS), the console's answer: the port's kernel answered
 * success, because its mkdir ignored EEXIST. XCreateSaveGame, the only caller in the game, is native below and
 * needs the console's answer to tell a new save from an existing one. */
static uint32_t make_directory(const char *host)
{
    xplat_stat_t st;

    if (xplat_stat(host, &st) == 0)
        return XB_STATUS_OBJECT_NAME_COLLISION;
    if (!parent_exists(host))
        return XB_STATUS_OBJECT_PATH_NOT_FOUND;
    if (xplat_mkdir(host) != 0)
        return status_from_errno(errno, host);
    return XB_STATUS_SUCCESS;
}

/* A folder as RemoveDirectoryA removes it: only when empty (ERROR_DIR_NOT_EMPTY otherwise; the kernel ignored the
 * failure and answered success). */
static uint32_t remove_directory(const char *host)
{
    xplat_stat_t st;

    if (xplat_stat(host, &st) != 0)
        return parent_exists(host) ? XB_STATUS_OBJECT_NAME_NOT_FOUND : XB_STATUS_OBJECT_PATH_NOT_FOUND;
    if (!st.is_dir)
        return XB_STATUS_OBJECT_PATH_NOT_FOUND;
    if (xplat_remove(host) != 0)
        return errno == EEXIST ? XB_STATUS_DIRECTORY_NOT_EMPTY : status_from_errno(errno, host);
    return XB_STATUS_SUCCESS;
}

/* CreateDirectoryA(name, security) -> BOOL. */
void bro_xapi_create_directory_a(void)
{
    char host[HOST_PATH_MAX];
    uint32_t status;

    if (!native_on()) {
        sub_001ED5D0_lifted();
        return;
    }
    if ((status = path_arg(arg(0), host, sizeof host)) == 0)
        status = make_directory(host);
    if (status) {
        set_last_status(status);
        finish(0, 2);
        return;
    }
    finish(1, 2);
}

/* RemoveDirectoryA(name) -> BOOL. */
void bro_xapi_remove_directory_a(void)
{
    char host[HOST_PATH_MAX];
    uint32_t status;

    if (!native_on()) {
        sub_001ED63C_lifted();
        return;
    }
    if ((status = path_arg(arg(0), host, sizeof host)) == 0)
        status = remove_directory(host);
    if (status) {
        set_last_status(status);
        finish(0, 1);
        return;
    }
    finish(1, 1);
}

/* ---- GetDiskFreeSpaceExA 0x001E9827, XGetDiskClusterSizeA 0x001E9CC8, GetFileAttributesExA 0x001E9E02 -------------- */

/* The folder a volume query opens (NtOpenFile of a directory); a status. The lifted functions turn
 * ERROR_FILE_NOT_FOUND into ERROR_PATH_NOT_FOUND. */
static uint32_t volume_folder(uint32_t va, char *host, size_t cap)
{
    xplat_stat_t st;
    uint32_t status = path_arg(va, host, cap);

    if (status)
        return status;
    if (xplat_stat(host, &st) != 0 || !st.is_dir)
        return XB_STATUS_OBJECT_PATH_NOT_FOUND;
    return XB_STATUS_SUCCESS;
}

/* GetDiskFreeSpaceExA(folder, *free to caller, *total, *total free) -> BOOL. The kernel reports FATX's 16 KB clusters
 * and the host volume's free and total space in whole clusters (fstatvfs), and the lifted code multiplies back:
 * the same numbers here. */
void bro_xapi_get_disk_free_space_ex_a(void)
{
    char host[HOST_PATH_MAX];
    uint64_t avail = 0, total = 0;
    uint32_t status;
    const uint32_t free_va = arg(1), total_va = arg(2), total_free_va = arg(3);

    if (!native_on()) {
        sub_001E9827_lifted();
        return;
    }
    if ((status = volume_folder(arg(0), host, sizeof host)) != 0) {
        set_last_status(status);
        finish(0, 4);
        return;
    }
    if (host_free_space(host, &avail, &total) != 0) {
        avail = 524288ull * XBOX_CLUSTER_BYTES;     /* the kernel's fallback geometry */
        total = 1048576ull * XBOX_CLUSTER_BYTES;
    }
    avail = avail / XBOX_CLUSTER_BYTES * XBOX_CLUSTER_BYTES;
    total = total / XBOX_CLUSTER_BYTES * XBOX_CLUSTER_BYTES;
    if (free_va && guest_ok(free_va, 8)) {
        MEM32(free_va) = (uint32_t)avail;
        MEM32(free_va + 4u) = (uint32_t)(avail >> 32);
    }
    if (total_va && guest_ok(total_va, 8)) {
        MEM32(total_va) = (uint32_t)total;
        MEM32(total_va + 4u) = (uint32_t)(total >> 32);
    }
    if (total_free_va && guest_ok(total_free_va, 8)) {
        MEM32(total_free_va) = (uint32_t)avail;
        MEM32(total_free_va + 4u) = (uint32_t)(avail >> 32);
    }
    finish(1, 4);
}

/* XGetDiskClusterSizeA(root) -> bytes a cluster (sectors a cluster x bytes a sector), 0 on failure. */
void bro_xapi_get_disk_cluster_size_a(void)
{
    char host[HOST_PATH_MAX];
    uint32_t status;

    if (!native_on()) {
        sub_001E9CC8_lifted();
        return;
    }
    if ((status = volume_folder(arg(0), host, sizeof host)) != 0) {
        set_last_status(status);
        finish(0, 1);
        return;
    }
    finish(XBOX_CLUSTER_BYTES, 1);
}

/* GetFileAttributesExA(name, level, *data) -> BOOL: WIN32_FILE_ATTRIBUTE_DATA (attributes, creation, access and
 * write times, size high, size low) from NtQueryFullAttributesFile in the lifted code. */
void bro_xapi_get_file_attributes_ex_a(void)
{
    char host[HOST_PATH_MAX];
    const uint32_t data = arg(2);
    xplat_stat_t st;
    uint32_t status;
    uint64_t ft, size;

    if (!native_on()) {
        sub_001E9E02_lifted();
        return;
    }
    if ((status = path_arg(arg(0), host, sizeof host)) == 0 && xplat_stat(host, &st) != 0)
        status = parent_exists(host) ? XB_STATUS_OBJECT_NAME_NOT_FOUND : XB_STATUS_OBJECT_PATH_NOT_FOUND;
    if (status || !guest_ok(data, 36)) {
        set_last_status(status ? status : XB_STATUS_INVALID_PARAMETER);
        finish(0, 3);
        return;
    }
    ft = filetime_of(st.mtime_ns);
    size = st.is_dir ? 0 : st.size;
    MEM32(data) = st.is_dir ? XB_FILE_ATTRIBUTE_DIRECTORY : XB_FILE_ATTRIBUTE_NORMAL;
    MEM32(data + 4u) = (uint32_t)ft;
    MEM32(data + 8u) = (uint32_t)(ft >> 32);
    MEM32(data + 12u) = (uint32_t)ft;
    MEM32(data + 16u) = (uint32_t)(ft >> 32);
    MEM32(data + 20u) = (uint32_t)ft;
    MEM32(data + 24u) = (uint32_t)(ft >> 32);
    MEM32(data + 28u) = (uint32_t)(size >> 32);
    MEM32(data + 32u) = (uint32_t)size;
    finish(1, 3);
}

/* ---- WaitForSingleObjectEx 0x001E8615 (optional row) ---------------------------------------------------------------- */

/* WaitForSingleObjectEx(h, milliseconds, alertable) -> wait result. A wait on one of this layer's handles: a file
 * object is signalled whenever nothing is in flight, which is always here, so WAIT_OBJECT_0 at once; an alertable
 * wait first runs the thread's queued completions and answers WAIT_IO_COMPLETION when any ran, as the kernel's
 * alertable waits do (bridge_run_io_apcs). Everything else is the lifted function. Only needed if a run shows the
 * game waiting on a file handle (the kernel would not know the token). */
#ifdef BRO_XAPI_WAIT_ROW   /* defined only with the row in stand_in_functions.tsv (mkgen.sh then renames 0x001E8615) */
void bro_xapi_wait_for_single_object_ex(void)
{
    const uint32_t token = arg(0), alertable = arg(2);
    uint32_t result = XB_WAIT_OBJECT_0;

    if (!native_on() || !is_native(token)) {
        sub_001E8615_lifted();
        return;
    }
    if (alertable && xbox_RunDeferredIoApcs() > 0)
        result = XB_WAIT_IO_COMPLETION;
    finish(result, 3);
}
#endif

/* ---- save games ------------------------------------------------------------------------------------------------- */

#define SAVE_META_NAME "\\SaveMeta.xbx"

/* Reads a SaveMeta.xbx's "Name" as XapiVerifyGameName / XapiFillInSaveGameData do: the byte-order-mark check
 * (XapiValidateAndSkipUnicodeSignature passes when two bytes could be read, whatever they are), then the value.
 * 1 when found. */
static int read_meta_name(const char *host_meta, uint16_t out[SAVE_NAME_CHARS])
{
    static const uint16_t key[] = {'N', 'a', 'm', 'e', 0};
    unsigned char bytes[META_READ_MAX];
    uint16_t text[META_READ_MAX / 2];
    size_t got, i;
    FILE *fp = xplat_fopen(host_meta, "rb");

    if (!fp)
        return 0;
    got = fread(bytes, 1, sizeof bytes, fp);
    fclose(fp);
    if (got < 2)
        return 0;
    for (i = 0; 2 + 2 * i + 1 < got; i++)
        text[i] = (uint16_t)(bytes[2 + 2 * i] | (bytes[2 + 2 * i + 1] << 8));
    return bro_xapi_meta_value(text, i, key, out, SAVE_NAME_CHARS);
}

static int wide_equal(const uint16_t *a, const uint16_t *b)
{
    while (*a && *a == *b) {
        a++;
        b++;
    }
    return *a == *b;
}

/* XapiVerifyGameName 0x001E8EE0(meta path, name) -> 0 when the save's SaveMeta.xbx names `name`, else an error:
 * the open's (it is OPEN_ALWAYS, so an existing save folder without its meta file gets an empty one, as on the
 * console, and then fails the check), or ERROR_NO_MATCH (0x491). */
static uint32_t verify_game_name(const char *guest_meta, const uint16_t *name)
{
    char host[HOST_PATH_MAX];
    uint16_t found[SAVE_NAME_CHARS];
    xplat_stat_t st;

    if (!host_path(guest_meta, host, sizeof host))
        return XB_ERROR_PATH_NOT_FOUND;
    if (xplat_stat(host, &st) != 0) {
        FILE *fp;
        if (!parent_exists(host))
            return XB_ERROR_PATH_NOT_FOUND;
        if (!(fp = xplat_fopen(host, "wb")))
            return bro_xapi_dos_error(status_from_errno(errno, host));
        fclose(fp);
        return XB_ERROR_NO_MATCH;
    }
    if (st.is_dir)
        return XB_ERROR_ACCESS_DENIED;
    if (!read_meta_name(host, found))
        return XB_ERROR_NO_MATCH;
    return wide_equal(found, name) ? XB_ERROR_SUCCESS : XB_ERROR_NO_MATCH;
}

/* Every file and folder under a host folder, then the folder (XapiNukeDirectory 0x001EE163); a status. */
static uint32_t remove_tree(const char *host, int depth)
{
    xplat_dir *d;
    const char *entry;
    int is_dir;
    uint32_t status = XB_STATUS_SUCCESS;

    if (depth > 16 || !(d = xplat_opendir(host)))
        return depth > 16 ? XB_STATUS_UNSUCCESSFUL : status_from_errno(errno, host);
    while ((entry = xplat_readdir(d, &is_dir)) != NULL) {
        char full[HOST_PATH_MAX];
        if ((size_t)snprintf(full, sizeof full, "%s/%s", host, entry) >= sizeof full) {
            status = XB_STATUS_UNSUCCESSFUL;
            continue;
        }
        if (is_dir) {
            uint32_t s = remove_tree(full, depth + 1);
            if (s && !status)
                status = s;
        } else if (xplat_remove(full) != 0 && !status) {
            status = status_from_errno(errno, full);
        }
    }
    xplat_closedir(d);
    if (xplat_remove(host) != 0 && !status)
        status = status_from_errno(errno, host);
    return status;
}

/* lstrcpynA 0x001EABD6: at most size - 1 characters and a NUL into guest memory. */
static void guest_copy_cut(uint32_t va, const char *text, uint32_t size)
{
    uint32_t i;

    if (!size || !guest_ok(va, size))
        return;
    for (i = 0; i + 1 < size && text[i]; i++)
        MEM8(va + i) = (uint8_t)text[i];
    MEM8(va + i) = 0;
}

/* Writes a new save's SaveMeta.xbx (the lifted code: NtCreateFile FILE_OPEN_IF, write-through, then WriteFile of the
 * whole text from offset 0); 0 or the error. */
static uint32_t write_meta(const char *guest_meta, const uint16_t *name, size_t chars, int no_copy)
{
    char host[HOST_PATH_MAX];
    uint16_t text[152];
    unsigned char bytes[2 * 152];
    size_t n = bro_xapi_meta_text(name, chars, no_copy, text), i;
    xplat_stat_t st;
    FILE *fp;
    int failed;

    if (!host_path(guest_meta, host, sizeof host))
        return XB_ERROR_PATH_NOT_FOUND;
    fp = xplat_stat(host, &st) == 0 ? xplat_fopen(host, "r+b") : xplat_fopen(host, "w+b");
    if (!fp)
        return bro_xapi_dos_error(status_from_errno(errno, host));
    for (i = 0; i < n; i++) {
        bytes[2 * i] = (unsigned char)(text[i] & 0xFF);
        bytes[2 * i + 1] = (unsigned char)(text[i] >> 8);
    }
    errno = 0;
    failed = fwrite(bytes, 1, 2 * n, fp) != 2 * n;
    failed |= fflush(fp) != 0;
    if (failed) {
        int e = errno;
        fclose(fp);
        return e == ENOSPC ? XB_ERROR_DISK_FULL : XB_ERROR_GEN_FAILURE;
    }
    fclose(fp);
    return XB_ERROR_SUCCESS;
}

/* XCreateSaveGame(root, name, disposition, flags, *path buffer, buffer size) -> a Win32 error (0 on success).
 * The save's folder is root + the name's 12-digit hash (XapiSaveGameHashEncode), so existing saves keep their
 * folders. As the lifted function:
 *  - OPEN_EXISTING: the folder's SaveMeta.xbx must name the save (XapiVerifyGameName), else its error.
 *  - Otherwise CreateDirectoryA. Made: SaveMeta.xbx written (0xFEFF "Name=" name "\r\n", "NoCopy=1\r\n" with
 *    XSAVEGAME_NOCOPY), a failure removes the folder and returns the error. Already there (ERROR_ALREADY_EXISTS):
 *    the meta must name this save, else ERROR_CANNOT_MAKE (another save's hash); then CREATE_NEW returns
 *    ERROR_ALREADY_EXISTS, the others go on. Any other CreateDirectoryA error is returned.
 *  - Success: the folder with a final '\' into the buffer (lstrcpynA, the '\' only if it fits) and ERROR_SUCCESS.
 * XapiTouchDirectoryTimestamp (an existing save's folder time set to now) does nothing here, as in the port's kernel,
 * which accepted FileBasicInformation without setting it: the save menu's dates stay what they were. */
void bro_xapi_create_save_game(void)
{
    char path[296], meta[GUEST_PATH_MAX], host[HOST_PATH_MAX];
    uint16_t name[SAVE_NAME_READ];
    const uint32_t disposition = arg(2), flags = arg(3), buffer = arg(4), size = arg(5);
    size_t chars, len;
    uint32_t err, status;

    if (!native_on()) {
        sub_001E8FBC_lifted();
        return;
    }
    if (guest_cstr(arg(0), path, sizeof path - 13) < 0) {
        finish(XB_ERROR_INVALID_PARAMETER, 6);
        return;
    }
    chars = guest_wstr(arg(1), name, sizeof name / sizeof name[0]);
    len = strlen(path);
    bro_xapi_save_folder_name(name, chars, path + len);
    len = strlen(path);
    snprintf(meta, sizeof meta, "%s%s", path, SAVE_META_NAME);

    if (disposition == XB_OPEN_EXISTING) {
        if ((err = verify_game_name(meta, name)) != 0) {
            finish(err, 6);
            return;
        }
    } else {
        status = host_path(path, host, sizeof host) ? make_directory(host) : XB_STATUS_OBJECT_PATH_NOT_FOUND;
        if (!status) {
            if ((err = write_meta(meta, name, chars, (flags & 1u) != 0)) != 0) {
                (void)remove_directory(host);
                finish(err, 6);
                return;
            }
        } else {
            int usable = 0;         /* the lifted code's ebx == 0: an existing folder that is this save */
            err = bro_xapi_dos_error(status);
            if (err == XB_ERROR_ALREADY_EXISTS) {
                if (verify_game_name(meta, name) != 0) {
                    finish(XB_ERROR_CANNOT_MAKE, 6);
                    return;
                }
                usable = 1;
            }
            if (disposition == XB_CREATE_NEW || !usable) {
                finish(err, 6);
                return;
            }
        }
    }
    if (buffer) {
        guest_copy_cut(buffer, path, size);
        if (size && len < size - 1u && guest_ok(buffer + (uint32_t)len, 2)) {
            MEM8(buffer + (uint32_t)len) = '\\';
            MEM8(buffer + (uint32_t)len + 1u) = 0;
        }
    }
    finish(XB_ERROR_SUCCESS, 6);
}

/* XDeleteSaveGame(root, name) -> a Win32 error. The lifted function: "\??\" + root + hash, the meta must name the
 * save (XapiVerifyGameName), then the folder and everything in it go (XapiNukeDirectory). The same path form goes
 * through the kernel's map here ("\??\U:" is the title's own drive link). */
void bro_xapi_delete_save_game(void)
{
    char root[264], path[GUEST_PATH_MAX], meta[GUEST_PATH_MAX + 16], host[HOST_PATH_MAX];
    uint16_t name[SAVE_NAME_READ];
    char folder[13];
    size_t chars;
    uint32_t err;

    if (!native_on()) {
        sub_001E921F_lifted();
        return;
    }
    if (guest_cstr(arg(0), root, sizeof root) < 0) {
        finish(XB_ERROR_INVALID_PARAMETER, 2);
        return;
    }
    chars = guest_wstr(arg(1), name, sizeof name / sizeof name[0]);
    bro_xapi_save_folder_name(name, chars, folder);
    snprintf(path, sizeof path, "\\??\\%s%s", root, folder);
    snprintf(meta, sizeof meta, "%s%s", path, SAVE_META_NAME);
    if ((err = verify_game_name(meta, name)) != 0) {
        finish(err, 2);
        return;
    }
    strcat(path, "\\");
    if (!host_path(path, host, sizeof host)) {
        finish(XB_ERROR_PATH_NOT_FOUND, 2);
        return;
    }
    finish(bro_xapi_dos_error(remove_tree(host, 0)), 2);
}

/* XapiFillInSaveGameData 0x001E8DDF for the entry just put into the find data: a folder whose SaveMeta.xbx has a
 * name. szSaveGameDirectory = root + folder + '\' (the '\' when it fits in 0x103), nothing more when the two are
 * 0xF7 long or more; then the name (127 characters at most) into szSaveGameName. 1 when it is a save. */
static int fill_save_data(uint32_t data, const struct native_handle *h, const char *entry, const xplat_stat_t *st)
{
    char directory[GUEST_PATH_MAX], meta[GUEST_PATH_MAX], host[HOST_PATH_MAX];
    uint16_t name[SAVE_NAME_CHARS];
    size_t n = strlen(entry), i;

    if (!st->is_dir || !guest_ok(data, SAVE_FIND_BYTES))
        return 0;
    snprintf(directory, sizeof directory, "%s%s%s", h->root, entry, n + h->root_len < 0x103 ? "\\" : "");
    guest_copy_cut(data + SAVE_FIND_DIRECTORY, directory, 260);
    if (n + h->root_len >= 0xF7)
        return 0;
    snprintf(meta, sizeof meta, "%s%s%s", h->root, entry, SAVE_META_NAME);
    if (!host_path(meta, host, sizeof host) || !read_meta_name(host, name))
        return 0;
    for (i = 0; i < SAVE_NAME_CHARS && name[i]; i++)
        MEM16(data + SAVE_FIND_NAME + 2u * (uint32_t)i) = name[i];
    MEM16(data + SAVE_FIND_NAME + 2u * (uint32_t)(i < SAVE_NAME_CHARS ? i : SAVE_NAME_CHARS - 1)) = 0;
    return 1;
}

/* The search's next save (its find data filled), or 0. */
static int next_save(struct native_handle *h, uint32_t data)
{
    char entry[260];
    xplat_stat_t st;

    while (next_entry(h, entry, sizeof entry, &st)) {
        put_find_data(data, entry, &st);
        if (fill_save_data(data, h, entry, &st))
            return 1;
    }
    return 0;
}

/* XFindFirstSaveGame(root, *XGAME_FIND_DATA) -> a search handle or -1. As the lifted function: FindFirstFileA of
 * root + "*" (its failure is returned as is), the first folder that is a save fills the data; none: ERROR_NO_MORE_FILES.
 * The handle is one of this layer's tokens, not the lifted function's 'EVBS' block; XFindNextSaveGame and
 * XFindClose know it. */
void bro_xapi_find_first_save_game(void)
{
    char root[264];
    const uint32_t data = arg(1);
    struct native_handle *h = NULL;
    uint32_t token = 0, status;
    int len;

    if (!native_on()) {
        sub_001E92EF_lifted();
        return;
    }
    len = guest_cstr(arg(0), root, sizeof root - 1);
    if (len <= 0 || root[len - 1] != '\\') {
        set_last_error(XB_ERROR_INVALID_PARAMETER);    /* FindFirstFileA of "<root>*" with no '\' before the '*' */
        finish(XB_INVALID_HANDLE, 2);
        return;
    }
    if ((status = open_search(root, "", KIND_SAVE_SEARCH, &token, &h)) != 0) {
        set_last_status(status);
        finish(XB_INVALID_HANDLE, 2);
        return;
    }
    snprintf(h->root, sizeof h->root, "%s", root);
    h->root_len = (uint32_t)len;
    if (!next_save(h, data)) {
        close_native(h);
        set_last_error(XB_ERROR_NO_MORE_FILES);
        finish(XB_INVALID_HANDLE, 2);
        return;
    }
    finish(token, 2);
}

/* XFindNextSaveGame(h, *XGAME_FIND_DATA) -> BOOL; at the end FALSE, ERROR_NO_MORE_FILES. */
void bro_xapi_find_next_save_game(void)
{
    const uint32_t token = arg(0), data = arg(1);
    struct native_handle *h;

    if (!native_on() || !is_native(token)) {
        sub_001E93F9_lifted();
        return;
    }
    if (!(h = handle_get(token, 1u << KIND_SAVE_SEARCH))) {
        set_last_status(XB_STATUS_INVALID_HANDLE);
        finish(0, 2);
        return;
    }
    if (!next_save(h, data)) {
        set_last_error(XB_ERROR_NO_MORE_FILES);
        finish(0, 2);
        return;
    }
    finish(1, 2);
}

/* XMountUtilityDrive(format clean) -> BOOL. The lifted function picks one of the cache partitions (Partition3-5,
 * reading Partition0.img's table), formats its image when asked, and links \??\Z: to it. The kernel's path map sends
 * Z:\ and every cache partition to <save dir>/Cache either way (kernel_path.c rules "Z:\", Partition3/4/5), and
 * formatting only ever rewrote the image file, never that folder; so the folder is made sure of and the drive is
 * mounted. No \??\Z: link is registered: nothing in the game opens "\??\Z:\..." (only XMountUtilityDrive names it). */
void bro_xapi_mount_utility_drive(void)
{
    char host[HOST_PATH_MAX];

    if (!native_on()) {
        sub_001E9B66_lifted();
        return;
    }
    if (host_path("Z:\\", host, sizeof host))
        (void)xplat_mkdirs(host);
    finish(1, 1);
}

/* ---- pure helpers ---------------------------------------------------------------------------------------------------- */

uint64_t bro_xapi_save_name_hash(const uint16_t *name, size_t chars)
{
    const uint64_t modulus = 0x0000FFFFFFFFFFC5ull;     /* 2^48 - 59, __aullrem's divisor in the lifted code */
    uint64_t h = 0;
    size_t i;

    for (i = 0; i < chars && name[i]; i++)
        h = (h * 65536u + name[i]) % modulus;           /* h < 2^48, so h * 2^16 + c fits in 64 bits */
    return h;
}

void bro_xapi_save_folder_name(const uint16_t *name, size_t chars, char out[13])
{
    const uint64_t h = bro_xapi_save_name_hash(name, chars);
    int i;

    for (i = 0; i < 12; i++) {
        const unsigned digit = (unsigned)(h >> (4 * i)) & 0xFu;   /* the lowest nibble goes last */
        out[11 - i] = (char)(digit > 9 ? digit + 0x37 : digit + 0x30);
    }
    out[12] = '\0';
}

static char fold(char c)
{
    return (char)((c >= 'A' && c <= 'Z') ? c + ('a' - 'A') : c);
}

int bro_xapi_name_matches(const char *pattern, const char *name)
{
    const char *star = NULL, *resume = NULL;

    if (!*pattern)
        return 1;
    while (*name) {
        if (*pattern == '*') {
            star = pattern++;
            resume = name;
        } else if (*pattern == '?' || (*pattern && fold(*pattern) == fold(*name))) {
            pattern++;
            name++;
        } else if (star) {
            pattern = star + 1;
            name = ++resume;
        } else {
            return 0;
        }
    }
    while (*pattern == '*')
        pattern++;
    return *pattern == '\0';
}

int bro_xapi_meta_value(const uint16_t *text, size_t chars, const uint16_t *key, uint16_t *out, size_t out_chars)
{
    size_t key_len = 0, line = 0;

    while (key[key_len])
        key_len++;
    if (!out_chars)
        return 0;
    while (line < chars) {
        size_t end = line, at;
        while (end + 1 < chars && !(text[end] == '\r' && text[end + 1] == '\n'))
            end++;
        if (end + 1 >= chars)
            return 0;               /* no "\r\n": the lifted parser reads on and meets the end of the file */
        for (at = line; at + key_len < end; at++) {
            if (memcmp(text + at, key, key_len * sizeof *key) == 0) {
                if (text[at + key_len] == '=') {
                    size_t n = end - (at + key_len + 1);
                    if (n > out_chars - 1)
                        n = out_chars - 1;
                    memcpy(out, text + at + key_len + 1, n * sizeof *out);
                    out[n] = 0;
                    return 1;
                }
                break;              /* the key without '=': the line is skipped */
            }
        }
        line = end + 2;
    }
    return 0;
}

size_t bro_xapi_meta_text(const uint16_t *name, size_t chars, int no_copy, uint16_t out[152])
{
    static const char tail[] = "NoCopy=1\r\n";
    size_t n = 0, i;

    out[n++] = 0xFEFF;
    out[n++] = 'N';
    out[n++] = 'a';
    out[n++] = 'm';
    out[n++] = 'e';
    out[n++] = '=';
    for (i = 0; i < chars && name[i] && n < 151; i++)
        out[n++] = name[i];
    if (n < 151)
        out[n++] = '\r';
    if (n < 151)
        out[n++] = '\n';
    for (i = 0; no_copy && tail[i] && n < 151; i++)
        out[n++] = (uint16_t)tail[i];
    return n;
}

uint32_t bro_xapi_dos_error(uint32_t status)
{
    switch (status) {
    case XB_STATUS_SUCCESS:                return XB_ERROR_SUCCESS;
    case XB_STATUS_INVALID_PARAMETER:      return XB_ERROR_INVALID_PARAMETER;
    case XB_STATUS_NO_MEMORY:              return XB_ERROR_NOT_ENOUGH_MEMORY;
    case XB_STATUS_INSUFFICIENT_RESOURCES: return XB_ERROR_NO_SYSTEM_RESOURCES;
    case XB_STATUS_ACCESS_DENIED:          return XB_ERROR_ACCESS_DENIED;
    case XB_STATUS_OBJECT_NAME_NOT_FOUND:  return XB_ERROR_FILE_NOT_FOUND;
    case XB_STATUS_OBJECT_PATH_NOT_FOUND:  return XB_ERROR_PATH_NOT_FOUND;
    case XB_STATUS_OBJECT_NAME_COLLISION:  return XB_ERROR_ALREADY_EXISTS;
    case 0xC000000Fu:                   return XB_ERROR_FILE_NOT_FOUND;    /* STATUS_NO_SUCH_FILE */
    case XB_STATUS_END_OF_FILE:            return XB_ERROR_HANDLE_EOF;
    case XB_STATUS_INVALID_HANDLE:         return XB_ERROR_INVALID_HANDLE;
    case XB_STATUS_UNSUCCESSFUL:           return XB_ERROR_GEN_FAILURE;
    case XB_STATUS_PENDING:                return XB_ERROR_IO_PENDING;
    case XB_STATUS_NO_MORE_FILES:          return XB_ERROR_NO_MORE_FILES;
    case XB_STATUS_FILE_IS_A_DIRECTORY:    return XB_ERROR_ACCESS_DENIED;
    case XB_STATUS_INVALID_DEVICE_REQUEST: return XB_ERROR_INVALID_FUNCTION;
    case XB_STATUS_SHARING_VIOLATION:      return XB_ERROR_SHARING_VIOLATION;  /* the console's; the kernel table lacks it */
    case XB_STATUS_DISK_FULL:              return XB_ERROR_DISK_FULL;          /* the same */
    case XB_STATUS_DIRECTORY_NOT_EMPTY:    return XB_ERROR_DIR_NOT_EMPTY;      /* the same */
    case 0xC0000005u:                   return 998u;                     /* STATUS_ACCESS_VIOLATION: ERROR_NOACCESS */
    default:                            return XB_ERROR_MR_MID_NOT_FOUND;   /* the kernel's answer for the rest */
    }
}
