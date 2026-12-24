/* ngl_vk's pipeline cache file: its header, its checks, where it lives and how it is written.
 * [rexglue-native thread2] 2026-12-07 vkcache (helpers/vkcache/VKCACHE.md).
 *
 * Why: every ngl_vk pipeline was made with no VkPipelineCache, so each start compiled every shader variant again.
 * Under load that is the slow part of a start (Big Red One: 3.9 s in the mesh pipelines in one Wine start; CoD3 and
 * cod3mp: 27 of 264 logged starts over 10 s, helpers/vkstart/STARTS.md). A driver can reuse what it compiled before
 * when it is given the cache data of an earlier run: this file keeps that data between runs.
 *
 * Nothing here calls Vulkan, so the checks and the writing are tested on the host with made-up data
 * (helpers/vkcache/test/pcache_test.c). ngl_vk.c does the Vulkan half (vkCreatePipelineCache, vkGetPipelineCacheData).
 *
 * The file: our header (NVPC_HEADER_BYTES, every number least significant byte first, so a file is read the same on
 * every PC), then the driver's cache data exactly as vkGetPipelineCacheData gave it.
 *     0  magic "NGLVKPC\n"        8 bytes
 *     8  format version           u32 (NVPC_VERSION)
 *    12  header size              u32 (NVPC_HEADER_BYTES)
 *    16  vendorID                 u32 \
 *    20  deviceID                 u32  | VkPhysicalDeviceProperties of the GPU that made the data: the key. A new
 *    24  driverVersion            u32  | driver or another GPU gives another key, and the file is left unused.
 *    28  pipelineCacheUUID        16   /
 *    44  reserved                 u32 (0)
 *    48  data length              u64
 *    56  data checksum            u64 (FNV-1a, 64 bits, over the data)
 * The data then starts with Vulkan's own header (VkPipelineCacheHeaderVersionOne: headerSize, headerVersion,
 * vendorID, deviceID, pipelineCacheUUID, also least significant byte first), checked against the same key: a driver
 * is meant to ignore data that isn't its own, but not every driver did, so nothing reaches it that we can tell is
 * wrong.
 *
 * Writing is atomic: the bytes go into a temporary file in the same folder (its name has the process's number, so two
 * copies of a game never share one), flushed to the disk, then renamed over the file (rename on Linux, MoveFileExW
 * with MOVEFILE_REPLACE_EXISTING on Windows). A reader sees the old file or the new one, never half of one; a crash
 * leaves at most a stray temporary file, which the next save of the same process number replaces. Paths are UTF-8
 * (on Windows turned into UTF-16 for the wide functions, so any folder name works).
 *
 * Only ngl_vk.c and the host test include this file: every function is static. */
#ifndef NGL_VK_PCACHE_H
#define NGL_VK_PCACHE_H

#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <io.h>         /* _commit, _fileno */
#include <wchar.h>      /* _wfopen, _wremove, _wgetenv */
#else
#include <sys/stat.h>   /* mkdir */
#include <sys/types.h>
#include <unistd.h>     /* fsync, getpid */
#endif

#define NVPC_MAGIC "NGLVKPC\n"
#define NVPC_MAGIC_BYTES 8u
#define NVPC_VERSION 1u
#define NVPC_HEADER_BYTES 64u
#define NVPC_VULKAN_HEADER_BYTES 32u            /* VkPipelineCacheHeaderVersionOne's size */
#define NVPC_VULKAN_HEADER_VERSION_ONE 1u       /* VK_PIPELINE_CACHE_HEADER_VERSION_ONE */
#define NVPC_UUID_BYTES 16u                     /* VK_UUID_SIZE */
/* The most cache data kept (64 MB). Ours is a few MB at most (about 100 pipelines); more says a driver is keeping
 * something it shouldn't, and a file that large would slow every start it was meant to speed up. */
#define NVPC_MAX_DATA_BYTES (64u * 1024u * 1024u)
#define NVPC_PATH_BYTES 1024u                   /* a folder or file path, UTF-8, with its terminating zero */
#define NVPC_NAME_BYTES 33u                     /* a cache name: 1 to 32 characters */

/* What makes cache data usable: the GPU and driver that made it. */
struct nvpc_key {
    uint32_t vendor_id;
    uint32_t device_id;
    uint32_t driver_version;
    uint8_t uuid[NVPC_UUID_BYTES];              /* pipelineCacheUUID */
};

/* ------------------------------------------------------------------------------------------------------------------
 * Numbers in the file: least significant byte first, whatever the PC */

static void nvpc_put32(uint8_t *at, uint32_t value)
{
    for (unsigned i = 0; i < 4u; i++)
        at[i] = (uint8_t)(value >> (8u * i));
}

static void nvpc_put64(uint8_t *at, uint64_t value)
{
    for (unsigned i = 0; i < 8u; i++)
        at[i] = (uint8_t)(value >> (8u * i));
}

static uint32_t nvpc_get32(const uint8_t *at)
{
    uint32_t value = 0;

    for (unsigned i = 0; i < 4u; i++)
        value |= (uint32_t)at[i] << (8u * i);
    return value;
}

static uint64_t nvpc_get64(const uint8_t *at)
{
    uint64_t value = 0;

    for (unsigned i = 0; i < 8u; i++)
        value |= (uint64_t)at[i] << (8u * i);
    return value;
}

/* FNV-1a, 64 bits: catches a file cut short or damaged on the disk (not an attack; nothing here is secret). Linear in
 * the length, no table, and the same on every PC. */
static uint64_t nvpc_checksum(const uint8_t *data, size_t length)
{
    uint64_t hash = 0xCBF29CE484222325ull;

    for (size_t i = 0; i < length; i++) {
        hash ^= data[i];
        hash *= 0x100000001B3ull;
    }
    return hash;
}

/* What the file holds now, as far as this start knows: set when the file is loaded or saved. */
struct nvpc_known {
    int known;              /* 0: nothing known (no file loaded or saved this start): every save writes */
    uint64_t bytes;         /* its data's size */
    uint64_t checksum;      /* its data's checksum (nvpc_checksum) */
};

/* 1 when DATA is exactly what the file holds (same size and same checksum), so a save can skip the write; 0 when it
 * must write. The size alone never decides: other contents can have the same size, and skipping those would lose a
 * real update. *CHECKSUM gets DATA's checksum, for the record after a write. */
static int nvpc_same_as_file(const struct nvpc_known *file, const uint8_t *data, size_t length, uint64_t *checksum)
{
    *checksum = nvpc_checksum(data, length);
    return file->known && file->bytes == (uint64_t)length && file->checksum == *checksum;
}

/* ------------------------------------------------------------------------------------------------------------------
 * The header */

/* Our header for `length` bytes of data made under `key`, into out (NVPC_HEADER_BYTES). */
static void nvpc_make_header(uint8_t out[NVPC_HEADER_BYTES], const struct nvpc_key *key, const uint8_t *data,
                             size_t length)
{
    memset(out, 0, NVPC_HEADER_BYTES);
    memcpy(out, NVPC_MAGIC, NVPC_MAGIC_BYTES);
    nvpc_put32(out + 8, NVPC_VERSION);
    nvpc_put32(out + 12, NVPC_HEADER_BYTES);
    nvpc_put32(out + 16, key->vendor_id);
    nvpc_put32(out + 20, key->device_id);
    nvpc_put32(out + 24, key->driver_version);
    memcpy(out + 28, key->uuid, NVPC_UUID_BYTES);
    nvpc_put32(out + 44, 0);
    nvpc_put64(out + 48, (uint64_t)length);
    nvpc_put64(out + 56, nvpc_checksum(data, length));
}

/* Whether a whole file (file, file_length bytes) is cache data this GPU and driver (key) can use. 0: yes, and
 * *data / *length are the driver's part of it (inside file). -1: no, and why says which check failed, in words for
 * the log line. Every check, in the order a damaged or foreign file would fail them. */
static int nvpc_check(const uint8_t *file, size_t file_length, const struct nvpc_key *key, const uint8_t **data,
                      size_t *length, char *why, size_t why_bytes)
{
    uint64_t data_length;
    const uint8_t *vulkan;
    uint32_t vulkan_header_bytes;

#define NVPC_REFUSE(...)                                                                                              \
    do {                                                                                                              \
        snprintf(why, why_bytes, __VA_ARGS__);                                                                        \
        return -1;                                                                                                    \
    } while (0)
    *data = NULL;
    *length = 0;
    if (file_length < NVPC_HEADER_BYTES)
        NVPC_REFUSE("shorter than its header (%zu bytes)", file_length);
    if (memcmp(file, NVPC_MAGIC, NVPC_MAGIC_BYTES) != 0)
        NVPC_REFUSE("not an ngl_vk pipeline cache file (its first bytes)");
    if (nvpc_get32(file + 8) != NVPC_VERSION)
        NVPC_REFUSE("format version %u, not %u", nvpc_get32(file + 8), NVPC_VERSION);
    if (nvpc_get32(file + 12) != NVPC_HEADER_BYTES)
        NVPC_REFUSE("header size %u, not %u", nvpc_get32(file + 12), NVPC_HEADER_BYTES);
    if (nvpc_get32(file + 16) != key->vendor_id || nvpc_get32(file + 20) != key->device_id)
        NVPC_REFUSE("made on another GPU (vendor 0x%04x device 0x%04x; this one 0x%04x 0x%04x)", nvpc_get32(file + 16),
                    nvpc_get32(file + 20), key->vendor_id, key->device_id);
    if (nvpc_get32(file + 24) != key->driver_version)
        NVPC_REFUSE("made with another driver version (0x%08x; this one 0x%08x)", nvpc_get32(file + 24),
                    key->driver_version);
    if (memcmp(file + 28, key->uuid, NVPC_UUID_BYTES) != 0)
        NVPC_REFUSE("another pipelineCacheUUID (the driver changed)");
    data_length = nvpc_get64(file + 48);
    if (data_length != (uint64_t)(file_length - NVPC_HEADER_BYTES))
        NVPC_REFUSE("its data is %zu bytes, the header says %llu (cut short or grown)", file_length - NVPC_HEADER_BYTES,
                    (unsigned long long)data_length);
    if (data_length > NVPC_MAX_DATA_BYTES)
        NVPC_REFUSE("%llu bytes of data, more than the %u kept", (unsigned long long)data_length, NVPC_MAX_DATA_BYTES);
    if (nvpc_checksum(file + NVPC_HEADER_BYTES, (size_t)data_length) != nvpc_get64(file + 56))
        NVPC_REFUSE("its checksum doesn't match (damaged)");
    /* Vulkan's own header, at the start of the driver's data */
    vulkan = file + NVPC_HEADER_BYTES;
    if (data_length < NVPC_VULKAN_HEADER_BYTES)
        NVPC_REFUSE("its data is shorter than Vulkan's cache header (%llu bytes)", (unsigned long long)data_length);
    vulkan_header_bytes = nvpc_get32(vulkan);
    if (vulkan_header_bytes < NVPC_VULKAN_HEADER_BYTES || vulkan_header_bytes > data_length)
        NVPC_REFUSE("Vulkan's cache header says it is %u bytes", vulkan_header_bytes);
    if (nvpc_get32(vulkan + 4) != NVPC_VULKAN_HEADER_VERSION_ONE)
        NVPC_REFUSE("Vulkan's cache header version %u, not %u", nvpc_get32(vulkan + 4), NVPC_VULKAN_HEADER_VERSION_ONE);
    if (nvpc_get32(vulkan + 8) != key->vendor_id || nvpc_get32(vulkan + 12) != key->device_id)
        NVPC_REFUSE("Vulkan's cache header names another GPU");
    if (memcmp(vulkan + 16, key->uuid, NVPC_UUID_BYTES) != 0)
        NVPC_REFUSE("Vulkan's cache header has another pipelineCacheUUID");
#undef NVPC_REFUSE
    *data = vulkan;
    *length = (size_t)data_length;
    return 0;
}

/* ------------------------------------------------------------------------------------------------------------------
 * Names and folders */

/* A cache name is a file name on every system: 1 to 32 of A-Z a-z 0-9 . _ -, not starting with a dot. */
static int nvpc_name_ok(const char *name)
{
    size_t length;

    if (!name || !name[0] || name[0] == '.')
        return 0;
    length = strlen(name);
    if (length >= NVPC_NAME_BYTES)
        return 0;
    for (size_t i = 0; i < length; i++) {
        const char c = name[i];

        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' ||
              c == '-'))
            return 0;
    }
    return 1;
}

#if defined(_WIN32)
/* UTF-8 to UTF-16 for the wide functions (Windows' narrow ones use the system's code page, which can't name every
 * folder). 0 when it fits and is valid UTF-8. */
static int nvpc_wide(const char *utf8, wchar_t *out, int out_count)
{
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, -1, out, out_count) > 0 ? 0 : -1;
}
#endif

/* The per-user cache folder for program `app`, UTF-8, with ngl_vk's own folder in it:
 *   Linux:   $XDG_CACHE_HOME/<app>/ngl_vk, or ~/.cache/<app>/ngl_vk (XDG: an absolute path only, else ignored)
 *   Windows: %LOCALAPPDATA%\<app>\ngl_vk
 * 0, or -1 when there is no such folder (no HOME, no LOCALAPPDATA) or it is too long. */
static int nvpc_default_folder(const char *app, char *out, size_t out_bytes)
{
    int written;
#if defined(_WIN32)
    const wchar_t *local = _wgetenv(L"LOCALAPPDATA");
    char base[NVPC_PATH_BYTES];

    if (!local || !local[0] ||
        WideCharToMultiByte(CP_UTF8, 0, local, -1, base, (int)sizeof base, NULL, NULL) <= 0)
        return -1;
    written = snprintf(out, out_bytes, "%s\\%s\\ngl_vk", base, app);
#else
    const char *xdg = getenv("XDG_CACHE_HOME");
    const char *home = getenv("HOME");

    if (xdg && xdg[0] == '/')
        written = snprintf(out, out_bytes, "%s/%s/ngl_vk", xdg, app);
    else if (home && home[0] == '/')
        written = snprintf(out, out_bytes, "%s/.cache/%s/ngl_vk", home, app);
    else
        return -1;
#endif
    return written > 0 && (size_t)written < out_bytes ? 0 : -1;
}

/* The file's path: folder/name.pcache. 0, or -1 when it doesn't fit. */
static int nvpc_file_path(const char *folder, const char *name, char *out, size_t out_bytes)
{
#if defined(_WIN32)
    const char separator = '\\';
#else
    const char separator = '/';
#endif
    size_t folder_length = strlen(folder);
    int written;

    /* (a folder given with its own separator at the end gets no second one) */
    if (folder_length && (folder[folder_length - 1] == '/' || folder[folder_length - 1] == '\\'))
        written = snprintf(out, out_bytes, "%s%s.pcache", folder, name);
    else
        written = snprintf(out, out_bytes, "%s%c%s.pcache", folder, separator, name);
    return written > 0 && (size_t)written < out_bytes ? 0 : -1;
}

/* Makes one folder; an existing one is fine. */
static int nvpc_make_one_folder(const char *path)
{
#if defined(_WIN32)
    wchar_t wide[NVPC_PATH_BYTES];
    DWORD attributes;

    if (nvpc_wide(path, wide, (int)NVPC_PATH_BYTES))
        return -1;
    if (CreateDirectoryW(wide, NULL))
        return 0;
    attributes = GetFileAttributesW(wide);
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) ? 0 : -1;
#else
    struct stat status;

    if (mkdir(path, 0755) == 0)
        return 0;
    return errno == EEXIST && stat(path, &status) == 0 && S_ISDIR(status.st_mode) ? 0 : -1;
#endif
}

/* Makes a folder and the ones above it that are missing (mkdir -p). 0 when it is there at the end. */
static int nvpc_make_folders(const char *folder)
{
    char path[NVPC_PATH_BYTES];
    size_t length = strlen(folder);

    if (!length || length >= sizeof path)
        return -1;
    memcpy(path, folder, length + 1);
    /* each separator past the first character (a root "/", or after "C:" a "\"), with the path cut there */
    for (size_t i = 1; i < length; i++) {
        if (path[i] != '/' && path[i] != '\\')
            continue;
        if (i == 2 && path[1] == ':')       /* "C:\": the drive's root */
            continue;
        if (path[i - 1] == '/' || path[i - 1] == '\\')     /* "\\server\share" and doubled separators */
            continue;
        path[i] = '\0';
        nvpc_make_one_folder(path);          /* (an error here shows at the last one) */
        path[i] = folder[i];
    }
    return nvpc_make_one_folder(path);
}

/* The folder part of a file path (up to its last separator), into out. 0, or -1 when there is none. */
static int nvpc_folder_of(const char *file, char *out, size_t out_bytes)
{
    const char *last = NULL;

    for (const char *c = file; *c; c++)
        if (*c == '/' || *c == '\\')
            last = c;
    if (!last || (size_t)(last - file) >= out_bytes)
        return -1;
    memcpy(out, file, (size_t)(last - file));
    out[last - file] = '\0';
    return 0;
}

/* ------------------------------------------------------------------------------------------------------------------
 * Reading and writing */

static FILE *nvpc_open(const char *path, const char *mode);
static void nvpc_remove(const char *path);

/* Whether files can be made in folder (made first if missing): a probe file (named with the process's number) is
 * written, closed and removed. 0: yes. -1: the folder can't be made or written (a read-only install or share, a file
 * where a folder should be, no permission), and ngl_vk then keeps the cache in memory only (BRO review 2026-12-07). */
static int nvpc_folder_writable(const char *folder)
{
    char probe[NVPC_PATH_BYTES + 48];
    FILE *file;
    int ok;

    if (nvpc_make_folders(folder))
        return -1;
#if defined(_WIN32)
    snprintf(probe, sizeof probe, "%s\\.ngl_vk-write-test-%lu", folder, (unsigned long)GetCurrentProcessId());
#else
    snprintf(probe, sizeof probe, "%s/.ngl_vk-write-test-%ld", folder, (long)getpid());
#endif
    file = nvpc_open(probe, "wb");
    if (!file)
        return -1;
    ok = fputc('x', file) != EOF;
    ok = (fclose(file) == 0) && ok;
    nvpc_remove(probe);
    return ok ? 0 : -1;
}

static FILE *nvpc_open(const char *path, const char *mode)
{
#if defined(_WIN32)
    wchar_t wide[NVPC_PATH_BYTES], wide_mode[8];

    if (nvpc_wide(path, wide, (int)NVPC_PATH_BYTES) || nvpc_wide(mode, wide_mode, 8))
        return NULL;
    return _wfopen(wide, wide_mode);
#else
    return fopen(path, mode);
#endif
}

static void nvpc_remove(const char *path)
{
#if defined(_WIN32)
    wchar_t wide[NVPC_PATH_BYTES];

    if (!nvpc_wide(path, wide, (int)NVPC_PATH_BYTES))
        _wremove(wide);
#else
    remove(path);
#endif
}

/* The whole file at path, into a new buffer (*bytes, *length; free() it). 1: read. 0: there is no file (the first
 * run: not an error). -1: it couldn't be read or is larger than any good file (why says which). */
static int nvpc_read_file(const char *path, uint8_t **bytes, size_t *length, char *why, size_t why_bytes)
{
    FILE *file;
    long size;
    uint8_t *buffer;

    *bytes = NULL;
    *length = 0;
    file = nvpc_open(path, "rb");
    if (!file) {
        if (errno == ENOENT)
            return 0;
        snprintf(why, why_bytes, "it can't be opened (%s)", strerror(errno));
        return -1;
    }
    if (fseek(file, 0, SEEK_END) != 0 || (size = ftell(file)) < 0 || fseek(file, 0, SEEK_SET) != 0) {
        snprintf(why, why_bytes, "its size can't be read");
        fclose(file);
        return -1;
    }
    if ((unsigned long)size > (unsigned long)NVPC_HEADER_BYTES + NVPC_MAX_DATA_BYTES) {
        snprintf(why, why_bytes, "%ld bytes, more than any file ngl_vk writes", size);
        fclose(file);
        return -1;
    }
    buffer = (uint8_t *)malloc(size ? (size_t)size : 1u);
    if (!buffer || fread(buffer, 1, (size_t)size, file) != (size_t)size) {
        snprintf(why, why_bytes, buffer ? "it couldn't be read to its end" : "no memory for it");
        free(buffer);
        fclose(file);
        return -1;
    }
    fclose(file);
    *bytes = buffer;
    *length = (size_t)size;
    return 1;
}

/* Writes our header and the data to path, atomically (see the top of this file), making its folder first. 0: written.
 * -1: not (why says why); the file that was there before is left as it was and no temporary file stays. */
static int nvpc_write_file(const char *path, const struct nvpc_key *key, const uint8_t *data, size_t length, char *why,
                           size_t why_bytes)
{
    char folder[NVPC_PATH_BYTES], temporary[NVPC_PATH_BYTES + 32];
    uint8_t header[NVPC_HEADER_BYTES];
    FILE *file;
    int ok;

    if (length > NVPC_MAX_DATA_BYTES) {
        snprintf(why, why_bytes, "%zu bytes of data, more than the %u kept", length, NVPC_MAX_DATA_BYTES);
        return -1;
    }
    if (nvpc_folder_of(path, folder, sizeof folder) || nvpc_make_folders(folder)) {
        snprintf(why, why_bytes, "its folder can't be made");
        return -1;
    }
#if defined(_WIN32)
    snprintf(temporary, sizeof temporary, "%s.%lu.tmp", path, (unsigned long)GetCurrentProcessId());
#else
    snprintf(temporary, sizeof temporary, "%s.%ld.tmp", path, (long)getpid());
#endif
    file = nvpc_open(temporary, "wb");
    if (!file) {
        snprintf(why, why_bytes, "its temporary file can't be made (%s)", strerror(errno));
        return -1;
    }
    nvpc_make_header(header, key, data, length);
    ok = fwrite(header, 1, sizeof header, file) == sizeof header && fwrite(data, 1, length, file) == length &&
         fflush(file) == 0;
    /* on the disk before the rename, so a power cut can't leave the new name on missing bytes */
#if defined(_WIN32)
    ok = ok && _commit(_fileno(file)) == 0;
#else
    ok = ok && fsync(fileno(file)) == 0;
#endif
    ok = (fclose(file) == 0) && ok;
    if (!ok) {
        snprintf(why, why_bytes, "its temporary file couldn't be written (%s)", strerror(errno));
        nvpc_remove(temporary);
        return -1;
    }
#if defined(_WIN32)
    {
        wchar_t wide_temporary[NVPC_PATH_BYTES + 32], wide_path[NVPC_PATH_BYTES];

        ok = !nvpc_wide(temporary, wide_temporary, (int)(NVPC_PATH_BYTES + 32)) &&
             !nvpc_wide(path, wide_path, (int)NVPC_PATH_BYTES) &&
             MoveFileExW(wide_temporary, wide_path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
        if (!ok)
            snprintf(why, why_bytes, "it couldn't replace the old file (Windows error %lu)",
                     (unsigned long)GetLastError());
    }
#else
    ok = rename(temporary, path) == 0;
    if (!ok)
        snprintf(why, why_bytes, "it couldn't replace the old file (%s)", strerror(errno));
#endif
    if (!ok) {
        nvpc_remove(temporary);
        return -1;
    }
    return 0;
}

#endif
