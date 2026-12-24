/* [acct2-bro] 2026-11-28 The game's own "reboot", done by starting the program again (bro_relaunch.h).
 *
 * Big Red One loads one level per boot of its image. Every way the shipped game goes from a level to another runs the
 * console command "reboot", Cmd_RelaunchTitle_f (0x002CFA40): the end of a mission (G_CheckMissionEnd 0x00252C10),
 * the mission menu's Continue and Retry (MissionSuccessFailMenu_HandleSelect 0x003341E0, _OnRetryYes 0x0032D340,
 * _ReloadCheckpoint 0x003307A0), the front end's chapter choices (0x00312580, 0x003125B0, 0x003125D0) and the autosave
 * menu (0x003339F0). It copies the 932 bytes of state at 0x008DCE30 (the chapter at +0x14, the chapters unlocked at
 * +0x18, the reload flag at +0x39C) into its launch data and calls XLaunchNewImageA("d:\default.xbe"), whose quick
 * reboot (HalReturnToFirmware, routine 2) boots the image again; the new boot's Sys_ReadLaunchInfo (0x002221B0) copies
 * the state back and makes the chapter "+devmap <its map>" (bro_launch_info, bro_pad.c). Nothing in the engine is
 * made for a second level in one boot: BG_InitWeapons (0x002CDF00) returns at once when its flag 0x0098AD38 is set,
 * and nothing clears it, so the next level keeps the weapon table the last one's shutdown freed (G_FreeAnimTrees
 * 0x0024FE10 and CG_Shutdown 0x0027CC30 free 0x0095F59C); and G_InitGame (0x00273790) takes the entities as a fresh
 * boot leaves them. xboxrecomp ended the process at the reboot, so the campaign stopped at the first level's end, and
 * a level command in a level (map, devmap) loaded the next level into the old boot's state and crashed (sub_00292FE0
 * from G_UpdateEntityStringHashes, sub_00323870 reading a freed weapon).
 *
 * Here, as CoD3's port does for its own reboots (COD_3_WAW_Setup-tool/recomp/src/game/relaunch.h):
 *   - the reboot starts the program again with the launch data page in BRO_LAUNCH_PAGE (hex): on Linux this process
 *     image again (execv, after the exit-time work, so the PID and the log stay), on Windows a new process before this
 *     one ends (the window closes and opens again);
 *   - the new program puts the page back before the game starts (xbox_SetLaunchDataPage), and Sys_ReadLaunchInfo reads
 *     it as the original does;
 *   - a level command once a level has run starts the program again with that command as its command line
 *     (launch type 3, as a debugger's launch), so each level has its own boot. [acct2-bro] 2026-11-28 bro1128 S2: it
 *     is caught at the game's own handler, SV_Map_f (bro_sv_map_f, a stand-in whose body is the game's), so every way
 *     a map command comes is covered: the game's console, Cbuf (F2's console, BRO_BINDS_TEST), the game's own.
 * One-off test switches (BRO_DEVMAP, BRO_BINDS_TEST, BRO_F2_TEST, RECOMP_CMDLINE) aren't handed on. BRO_RELAUNCH=0
 * keeps the old ending (the program ends at the reboot; level commands load in place). BRO_RELAUNCH_PROBE=1 (Linux)
 * logs BG_InitWeapons' flag and its table's pointer and owner whenever they change; BRO_RELAUNCH_TEST_CHAPTER=N (tests)
 * makes a reboot's chapter N, as the mission menu's Continue does before its reboot (0x0032D450: chapter + 1). */
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "recomp_types.h"           /* MEM8, MEM32 */
#include "bro_relaunch.h"
#include "bro_log.h"

#if defined(_WIN32)
#include <windows.h>
#else
#include <fcntl.h>
#include <pthread.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

/* [acct2-bro] 2026-11-29 the sub-process host (xplat/subhost, SUBPROCESS-2026-11-29.md): started by it, the program's
 * window is inside the host's window, and a restart is the host's to start, in that same window. Without the host
 * (or without ngl_vk/include/subhost_child.h, on the include path with ngl_vk) nothing changes. */
#if defined(__has_include)
#if __has_include(<subhost_child.h>)
#define SUBHOST_CHILD_IMPLEMENTATION
#include <subhost_child.h>
#define BRO_SUBHOST 1
#endif
#endif

/* xboxrecomp's (bro/patches/xboxrecomp-title-reboot.patch, kernel.h) */
typedef void (*xbox_reboot_hook_fn)(uint32_t routine, uint32_t launch_page);
void xbox_SetRebootHook(xbox_reboot_hook_fn fn);
uint32_t xbox_SetLaunchDataPage(const void *page, uint32_t size);
uint32_t xbox_GetLaunchDataPage(void);

#define PAGE_BYTES      0x1000u
#define PAGE_PATH       8u              /* LAUNCH_DATA_PAGE.Header.szLaunchPath */
#define PAGE_DATA       0x400u          /* LAUNCH_DATA_PAGE.LaunchData (3072 bytes) */
#define DATA_CHAPTER    0x14u           /* 0x008DCE44 g_currentChapter in Cmd_RelaunchTitle_f's copy of 0x008DCE30 */
#define DATA_UNLOCKED   0x18u           /* 0x008DCE48 g_chaptersUnlocked */
#define LAST_CHAPTER    13u             /* dragons_teeth: Cmd_RelaunchTitle_f keeps the chapter at most 0xD */
#define WEAPONS_DONE    0x0098AD38u     /* BG_InitWeapons' once-a-boot flag: a level has run in this boot */
#define WEAPON_TABLE    0x0095F59Cu     /* its weapon table (Z_MallocDebug 0x170) */
#define WEAPON_OWNER    0x0095F5A0u     /* who frees it: 1 the game (G_FreeAnimTrees), 2 the client (CG_Shutdown) */
#define ENV_PAGE        "BRO_LAUNCH_PAGE"
/* [bro1-native1] 2026-12-15 The disc holds two programs, each lifted to its own: the campaign (default.xbe) and
 * multiplayer (codmp_xboxf.xbe). Each launches the other with the same 932 bytes of state, so the reboot starts the
 * other port program, which sits next to this one under the same name with "mp" after it (bro, bromp). */
#if defined(BRO_MP)
#define THIS_IMAGE      "codmp_xboxf.xbe"
#define OTHER_IMAGE     "default.xbe"
#else
#define THIS_IMAGE      "default.xbe"
#define OTHER_IMAGE     "codmp_xboxf.xbe"
#endif
#define IMAGE_PATH      "\\Device\\CdRom0;" THIS_IMAGE  /* as XLaunchNewImageA("d:\default.xbe") writes it */

static unsigned char s_page[PAGE_BYTES];  /* the page to hand on (Linux: at exit) */
#if !defined(_WIN32)
static volatile int s_pending;            /* at exit: start again (at_exit) */
#endif
static uint32_t s_restored;               /* the page this program was started with */
static int s_start_other;                 /* the next program is the other one (bro <-> bromp) */

/* The other program's path from this one's: "mp" put before the extension, or taken away (in place; 0: can't be) */
#if defined(_WIN32)
typedef wchar_t path_char;
#define PATH_IS(c, x) ((c) == L##x)
#else
typedef char path_char;
#define PATH_IS(c, x) ((c) == x)
#endif
static int other_program(path_char *path, size_t size)
{
    size_t n = 0, end, i;

    while (path[n])
        n++;
    end = n;
#if defined(_WIN32)
    for (i = n; i > 0 && !PATH_IS(path[i - 1], '\\') && !PATH_IS(path[i - 1], '/'); i--)
        if (PATH_IS(path[i - 1], '.')) {
            end = i - 1;
            break;
        }
#endif
#if defined(BRO_MP)
    if (end < 3 || !PATH_IS(path[end - 2], 'm') || !PATH_IS(path[end - 1], 'p'))
        return 0;
    for (i = end; i <= n; i++)
        path[i - 2] = path[i];
#else
    if (n + 3 > size)
        return 0;
    for (i = n + 1; i-- > end;)
        path[i + 2] = path[i];
    path[end] = 'm';
    path[end + 1] = 'p';
#endif
    (void)size;
    return 1;
}

static int enabled(void)
{
    const char *v = getenv("BRO_RELAUNCH");

    return !(v && v[0] == '0' && !v[1]);
}

static void env_set(const char *key, const char *value)    /* value NULL: removed */
{
#if defined(_WIN32)
    SetEnvironmentVariableA(key, value);    /* the block CreateProcessW hands on */
#else
    if (value)
        setenv(key, value, 1);
    else
        unsetenv(key);
#endif
}

/* The page as hex, up to its last byte that isn't 0 (the rest is 0 again on the other side). */
static void hand_on(const unsigned char *page)
{
    static char hex[PAGE_BYTES * 2 + 1];
    size_t n = PAGE_BYTES, i;

    while (n && !page[n - 1])
        n--;
    for (i = 0; i < n; i++)
        snprintf(hex + i * 2, 3, "%02x", page[i]);
    hex[n * 2] = '\0';
    env_set(ENV_PAGE, hex);
    env_set("BRO_DEVMAP", NULL);            /* the page says where to go now */
    env_set("BRO_BINDS_TEST", NULL);        /* one-off test steps: not again in the next boot */
    env_set("BRO_F2_TEST", NULL);
    env_set("RECOMP_CMDLINE", NULL);
    env_set("BRO_RELAUNCH_TEST_CHAPTER", NULL);
}

#if defined(_WIN32)
static int start_again(void)
{
    static wchar_t exe[32768];
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    wchar_t *line = _wcsdup(GetCommandLineW());
    DWORD n = GetModuleFileNameW(NULL, exe, (DWORD)(sizeof exe / sizeof exe[0]));
    BOOL ok;

    if (!line || !n || n >= sizeof exe / sizeof exe[0]) {                            /* [waw-decomp/bro1] 2026-12-07 */
        free(line);         /* the copy was leaked when only the file name failed [waw-decomp/bro1] 2026-12-07 */
        return 0;
    }                                                                                /* [waw-decomp/bro1] 2026-12-07 */
    if (s_start_other && !other_program(exe, sizeof exe / sizeof exe[0]))
        return 0;
    bro_log_stop();     /* [bro1-native1] 2026-12-15 the next program gets the log's own file, not this one's pipe */
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;      /* the log goes on where this one's went */
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
    si.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
    si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    ok = CreateProcessW(exe, line, NULL, NULL, TRUE, 0, NULL, NULL, &si, &pi);
    free(line);
    if (!ok)
        return 0;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return 1;
}
#else
/* This process image again, with its arguments (/proc/self/cmdline); every descriptor past stderr closes on the exec
 * (the guest memory's mapping, the GPU, sound, the window's connection). Returns only when the exec failed. */
static void start_again(void)
{
    static char all[65536];
    char *argv[256];
    size_t len = 0, at;
    int argc = 0, fd;
    FILE *f = fopen("/proc/self/cmdline", "rb");

    if (!f)
        return;
    len = fread(all, 1, sizeof all - 1, f);
    fclose(f);
    all[len] = '\0';
    for (at = 0; at < len && argc < 255; at += strlen(all + at) + 1)
        argv[argc++] = all + at;
    argv[argc] = NULL;
    if (!argc)
        return;
    bro_log_stop();     /* [bro1-native1] 2026-12-15 the next program gets the log's own file, not this one's pipe */
#if defined(SYS_close_range)
    if (syscall(SYS_close_range, 3u, ~0u, 4u /* CLOSE_RANGE_CLOEXEC */) != 0)
#endif
        for (fd = 3; fd < 4096; fd++) {
            int flags = fcntl(fd, F_GETFD);

            if (flags >= 0)
                fcntl(fd, F_SETFD, flags | FD_CLOEXEC);
        }
    if (s_start_other) {
        static char exe[4096];
        ssize_t got = readlink("/proc/self/exe", exe, sizeof exe - 1);

        if (got > 0) {
            exe[got] = '\0';
            if (other_program(exe, sizeof exe)) {
                argv[0] = exe;
                execv(exe, argv);
                fprintf(stderr, "[relaunch] the other program, %s, isn't there\n", exe);
            }
        }
        return;
    }
    execv("/proc/self/exe", argv);
    fprintf(stderr, "[relaunch] couldn't start the program again; it ends here\n");
}

static void at_exit(void)
{
    if (s_pending)
        start_again();
}
#endif

#if defined(BRO_SUBHOST)
#if !defined(_WIN32)
extern char **environ;
#endif

/* [acct2-bro] 2026-11-29 Inside the host: the next program is this one with the same arguments and the BRO_* lines of
 * this environment (the page hand_on put there among them), less the one-off ones hand_on removed; the host starts it
 * in its window once this process has ended. 1 when the host has it. */
static int host_starts_next(void)
{
    static const char *const gone[] = { "BRO_DEVMAP", "BRO_BINDS_TEST", "BRO_F2_TEST", "RECOMP_CMDLINE",
                                        "BRO_RELAUNCH_TEST_CHAPTER" };
    const char *env[512];
    const char *argv[256];
    int argc = 0, n_env = 0, ok;
    size_t i;
#if defined(_WIN32)
    static char exe[32768 * 3];
    static char all[65536];
    static wchar_t wexe[32768];
    typedef wchar_t **(WINAPI *split_fn)(const wchar_t *, int *);
    HMODULE shell;
    split_fn split;
    wchar_t **wargv;
    int wargc = 0, at = 0, j;
    char *e;
    wchar_t *wenv = GetEnvironmentStringsW(), *w;
    DWORD n = GetModuleFileNameW(NULL, wexe, (DWORD)(sizeof wexe / sizeof wexe[0]));

    if (!n || n >= sizeof wexe / sizeof wexe[0] ||
        (s_start_other && !other_program(wexe, sizeof wexe / sizeof wexe[0])) ||
        !WideCharToMultiByte(CP_UTF8, 0, wexe, -1, exe, (int)sizeof exe, NULL, NULL))
        return 0;
    argv[argc++] = exe;
    /* shell32's CommandLineToArgvW, loaded here: the build links no shell32 */
    shell = LoadLibraryW(L"shell32.dll");
    split = shell ? (split_fn)(void (*)(void))GetProcAddress(shell, "CommandLineToArgvW") : NULL;
    wargv = split ? split(GetCommandLineW(), &wargc) : NULL;
    if (!wargv)
        return 0;                                   /* without its arguments the next program can't start */
    for (j = 1; wargv && j < wargc && argc < 255; j++) {
        int len = WideCharToMultiByte(CP_UTF8, 0, wargv[j], -1, all + at, (int)sizeof all - at, NULL, NULL);

        if (len <= 0)
            break;
        argv[argc++] = all + at;
        at += len;
    }
    if (wargv)
        LocalFree(wargv);
    /* the environment as UTF-8, its BRO_ lines (the block lives until this process ends) */
    for (w = wenv; w && *w && n_env < 400; w += wcslen(w) + 1) {
        int len = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);

        if (len <= 0 || wcsncmp(w, L"BRO_", 4) || !(e = (char *)malloc((size_t)len)))
            continue;
        WideCharToMultiByte(CP_UTF8, 0, w, -1, e, len, NULL, NULL);
        env[n_env++] = e;
    }
    if (wenv)
        FreeEnvironmentStringsW(wenv);
#else
    static char exe[4096];
    static char all[65536];
    size_t len = 0, at;
    ssize_t got = readlink("/proc/self/exe", exe, sizeof exe - 1);
    FILE *f = fopen("/proc/self/cmdline", "rb");
    char **e;

    if (got <= 0 || !f) {
        if (f)
            fclose(f);
        return 0;
    }
    exe[got] = '\0';
    if (s_start_other && !other_program(exe, sizeof exe)) {
        fclose(f);
        return 0;
    }
    len = fread(all, 1, sizeof all - 1, f);
    fclose(f);
    all[len] = '\0';
    argv[argc++] = exe;                             /* this program, by its own path; its arguments after argv[0] */
    for (at = strlen(all) + 1; at < len && argc < 255; at += strlen(all + at) + 1)
        argv[argc++] = all + at;
    for (e = environ; e && *e && n_env < 400; e++)
        if (!strncmp(*e, "BRO_", 4))
            env[n_env++] = *e;
#endif
    for (i = 0; i < sizeof gone / sizeof gone[0]; i++)
        env[n_env++] = gone[i];                     /* a bare name: the host leaves it out */
    argv[argc] = NULL;
    ok = subhost_child_spawn(argc, argv, n_env, env) == 0;
    fprintf(stderr, "[relaunch] %s\n", ok ? "the next program goes to the window's host (the window stays)"
                                          : "the window's host didn't take the next program");
    return ok;
}
#endif

/* Hands the page on and starts the program again; returns when it couldn't (the program then ends as before). On
 * Linux the start comes at exit (at_exit): later_exit 1 leaves that to the caller's exit, 0 exits here. */
static void relaunch(const unsigned char *page, int later_exit)
{
    memcpy(s_page, page, PAGE_BYTES);
    hand_on(s_page);
#if defined(BRO_SUBHOST)
    if (subhost_child_hosted()) {   /* [acct2-bro] 2026-11-29: the host starts it once this process has ended */
        if (!host_starts_next())
            return;
        bro_log_drain();    /* [bro1-native1] 2026-12-15 ExitProcess ends the log's thread where it is */
        if (!later_exit)
#if defined(_WIN32)
            ExitProcess(0);
#else
            exit(0);
#endif
        return;
    }
#endif
#if defined(_WIN32)
    (void)later_exit;
    if (!start_again()) {
        fprintf(stderr, "[relaunch] couldn't start the program again (error %lu); it ends here\n",
                (unsigned long)GetLastError());
        return;
    }
    if (!later_exit)
        ExitProcess(0);
#else
    s_pending = 1;
    if (!later_exit)
        exit(0);
#endif
}

/* The page's path names this image: XLaunchNewImageA writes "d:\default.xbe" as its device path, a ';' and the file
 * ("\Device\CdRom0;default.xbe", as the first run of this showed); the port's own type-3 pages write the same. */
static int names_image(const char *path, const char *image)
{
    const char *base = path, *p;

    for (p = path; *p; p++)
        if (*p == '\\' || *p == '/' || *p == ':' || *p == ';')
            base = p + 1;
    for (p = image; *p; p++, base++)
        if (tolower((unsigned char)*base) != *p)
            return 0;
    return *base == '\0';
}

/* HalReturnToFirmware (xboxrecomp's bridge), on the game's thread, just before the process ends. */
static void on_reboot(uint32_t routine, uint32_t page)
{
    unsigned char copy[PAGE_BYTES];
    char path[64];
    const char *test = getenv("BRO_RELAUNCH_TEST_CHAPTER");
    uint32_t i, type, chapter;

    if (routine != 2 || !page || !enabled())
        return;
    for (i = 0; i < sizeof path - 1 && MEM8(page + PAGE_PATH + i); i++)
        path[i] = (char)MEM8(page + PAGE_PATH + i);
    path[i] = '\0';
    s_start_other = names_image(path, OTHER_IMAGE);
    if (!s_start_other && !names_image(path, THIS_IMAGE)) {
        fprintf(stderr, "[relaunch] the game launched \"%s\", which this port doesn't have; it ends here\n", path);
        return;
    }
    for (i = 0; i < PAGE_BYTES; i++)
        copy[i] = MEM8(page + i);
    memcpy(&type, copy, 4);
    memcpy(&chapter, copy + PAGE_DATA + DATA_CHAPTER, 4);
    if (type == 0 && test && *test) {
        uint32_t unlocked, wanted = (uint32_t)strtoul(test, NULL, 10);

        memcpy(&unlocked, copy + PAGE_DATA + DATA_UNLOCKED, 4);
        fprintf(stderr, "[relaunch] BRO_RELAUNCH_TEST_CHAPTER: chapter %u made %u\n", chapter, wanted);
        chapter = wanted > LAST_CHAPTER ? LAST_CHAPTER : wanted;
        if (unlocked < chapter)
            unlocked = chapter;
        memcpy(copy + PAGE_DATA + DATA_CHAPTER, &chapter, 4);
        memcpy(copy + PAGE_DATA + DATA_UNLOCKED, &unlocked, 4);
    }
    fprintf(stderr, "[relaunch] the game's reboot (\"%s\", launch type %u, chapter %u): %s\n", path, type, chapter,
            s_start_other ? "the other program (" OTHER_IMAGE ") starts" : "the program starts again");
    relaunch(copy, 1);
}

int bro_relaunch_level_command(const char *line)
{
    static const char *const verbs[] = { "map", "devmap", "spmap", "spdevmap" };
    unsigned char page[PAGE_BYTES];
    char verb[16], text[256];
    size_t n = 0, i;
    const char *p = line;
    int known = 0;

    if (!line || !enabled() || !MEM8(WEAPONS_DONE))
        return 0;                       /* no level has run in this boot yet: in place, as the game does */
    while (*p == ' ' || *p == '\t' || *p == '\\' || *p == '/')
        p++;
    while (*p && *p != ' ' && *p != '\t' && n < sizeof verb - 1)
        verb[n++] = (char)tolower((unsigned char)*p++);
    verb[n] = '\0';
    for (i = 0; i < sizeof verbs / sizeof verbs[0]; i++)
        known |= !strcmp(verb, verbs[i]);
    while (*p == ' ' || *p == '\t')
        p++;
    if (!known || !*p || *p == '\n' || *p == '\r')
        return 0;
    snprintf(text, sizeof text, "+%s %s", verb, p);
    for (n = strlen(text); n && (text[n - 1] == '\n' || text[n - 1] == '\r' || text[n - 1] == ' '); n--)
        text[n - 1] = '\0';
    memset(page, 0, sizeof page);
    page[0] = 3;                        /* LDT_FROM_DEBUGGER_CMDLINE: the data is the command line */
    memcpy(page + PAGE_PATH, IMAGE_PATH, sizeof IMAGE_PATH);
    memcpy(page + PAGE_DATA, text, strlen(text) + 1);
    fprintf(stderr, "[relaunch] \"%s\" after a level (BG_InitWeapons' flag 0x%08X is set): the program starts again "
            "with \"%s\"\n", line, WEAPONS_DONE, text);
    relaunch(page, 0);
    return 0;                           /* couldn't: the caller gives the game the line as before */
}

/* [acct2-bro] 2026-11-28 bro1128 S2: SV_Map_f (0x002F3F40) is the handler of "map", "devmap" and "spmap"
 * (SV_AddOperatorCommands' Cmd_AddServerCommand calls); it reads its arguments from the game's tokenizer, cmd_argc
 * and cmd_argv (Cmd_Argc 0x002AAAC0, Cmd_Argv 0x002AAAA0). After a level it would load the next one into this boot
 * (BG_InitWeapons' kept flag, the freed weapon table: the crashes the relaunch removed), so then the program starts
 * again with the same command; before one (the boot's own "+devmap", "+map") the game's body runs as it is.
 * [acct2-bro] 2026-11-28 bro1128 L: a load can come here too, and it stays in this boot. "loadgame NAME"
 * (SV_LoadGame_f 0x002F4550) and the death reload "loadgame_restart" (SV_LoadLastSave_f 0x002F4510, with the name
 * SV_CheckAutosave 0x002CA360 makes, "save/autosave/MAP.svg") put "save/NAME.svg" at 0x0093EF68. CheckReloadStatus
 * (0x002F3DE0) loads a save of the level that is running in place (SV_MapRestart(1)), never through here; a save of
 * another level, or one the restart refused, it queues as "spmap save/NAME.svg" (spdevmap with sv_cheats): va's
 * argument is the copy of 0x0093EF68 at esp+0x18 (loc_002F3E44), not the map name read from the save (esp+0x98,
 * only for the same-level test). SV_Map_f takes an argument holding ".svg" (lowered, its own _strstr) as a save:
 * it reads the file for the map, sets ui_campaign and calls SV_SpawnServer(map, 1). Started again, the new boot
 * would need that file in its own file system; where the game writes its saves isn't shown (no save file in the
 * runs' save folders, the writer isn't named), so a save keeps the game's own body here, as before this guard:
 * a load is never turned into a fresh start. */
#define CMD_ARGC        0x00934248u     /* cmd_argc */
#define CMD_ARGV        0x0092DF90u     /* cmd_argv[]: guest char * */

/* [bro1-native1] 2026-12-15 campaign only: multiplayer changes maps in one boot with the engine's own commands */
#if !defined(BRO_MP)
void sub_002F3F40_lifted(void);         /* the game's own SV_Map_f (xboxrecomp-wrap-lifted.patch) */

/* 1 when the whole text fit in out */
static int guest_text(uint32_t address, char *out, size_t size)
{
    size_t i = 0;

    while (address && i + 1 < size && MEM8(address + i)) {
        out[i] = (char)MEM8(address + i);
        i++;
    }
    out[i] = '\0';
    return !address || !MEM8(address + i);
}

/* [acct2-bro] 2026-11-28 bro1128 L: SV_Map_f's own test for a save, on its lowered copy: ".svg" anywhere */
static int names_a_save(const char *argument)
{
    char low[160];
    size_t i;

    for (i = 0; argument[i] && i + 1 < sizeof low; i++)
        low[i] = (char)tolower((unsigned char)argument[i]);
    low[i] = '\0';
    return strstr(low, ".svg") != NULL;
}

void bro_sv_map_f(void)
{
    if (MEM32(CMD_ARGC) >= 2 && MEM8(WEAPONS_DONE) && enabled()) {
        char verb[32], map[160], line[200];
        int whole = guest_text(MEM32(CMD_ARGV), verb, sizeof verb);

        whole &= guest_text(MEM32(CMD_ARGV + 4u), map, sizeof map);
        if (!whole || names_a_save(map)) {  /* [acct2-bro] 2026-11-28 bro1128 L: a load (or a name too long): here */
            fprintf(stderr, "[relaunch] \"%s %.120s\" %s: the game loads it in this boot\n", verb, map,
                    whole ? "loads a save" : "is longer than the port hands on");
        } else {
            snprintf(line, sizeof line, "%s %s", verb, map);
            bro_relaunch_level_command(line);   /* returns only when it couldn't start the program again */
        }
    }
    sub_002F3F40_lifted();                  /* its ret takes the return address the caller pushed */
}
#endif /* BRO_MP */

#if !defined(_WIN32)
static long long now_ms(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

/* BRO_RELAUNCH_PROBE=1: BG_InitWeapons' flag, its table and the table's owner, each change logged. */
static void *probe(void *unused)
{
    uint32_t last[3] = { ~0u, ~0u, ~0u };
    long long start = now_ms();

    (void)unused;
    for (;;) {
        uint32_t now[3] = { MEM8(WEAPONS_DONE), MEM32(WEAPON_TABLE), MEM32(WEAPON_OWNER) };

        if (memcmp(now, last, sizeof now)) {
            fprintf(stderr, "[relaunch] probe %lld ms: BG_InitWeapons' flag %u, weapon table 0x%08X, owner %u\n",
                    now_ms() - start, now[0], now[1], now[2]);
            memcpy(last, now, sizeof last);
        }
        usleep(500);
    }
    return NULL;
}
#endif

void bro_relaunch_early(void)
{
#if !defined(_WIN32)
    atexit(at_exit);    /* first registered, so it runs last: after the settings' and the sound's exit work */
#endif
}

static int hex_digit(int c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    return c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

void bro_relaunch_init(void)
{
    const char *hex = getenv(ENV_PAGE);

    xbox_SetRebootHook(on_reboot);
    if (hex && *hex) {
        unsigned char page[PAGE_BYTES];
        size_t i, n = strlen(hex) / 2;
        uint32_t type, chapter;

        memset(page, 0, sizeof page);
        for (i = 0; i < n && i < PAGE_BYTES; i++) {
            int hi = hex_digit(hex[i * 2]), lo = hex_digit(hex[i * 2 + 1]);

            if (hi < 0 || lo < 0)
                break;
            page[i] = (unsigned char)(hi * 16 + lo);
        }
        memcpy(&type, page, 4);
        memcpy(&chapter, page + PAGE_DATA + DATA_CHAPTER, 4);
        s_restored = i == n ? xbox_SetLaunchDataPage(page, PAGE_BYTES) : 0;
        if (s_restored && type == 3)
            fprintf(stderr, "[relaunch] started again by the port: launch type 3 at 0x%08X, command line \"%.200s\"\n",
                    s_restored, (const char *)page + PAGE_DATA);
        else if (s_restored)
            fprintf(stderr, "[relaunch] started again by the game's reboot: launch type %u at 0x%08X, chapter %u\n",
                    type, s_restored, chapter);
        else
            fprintf(stderr, "[relaunch] %s isn't a launch data page; started without one\n", ENV_PAGE);
        env_set(ENV_PAGE, NULL);
    }
#if !defined(_WIN32)
    {
        const char *p = getenv("BRO_RELAUNCH_PROBE");
        pthread_t t;

        if (p && *p == '1' && pthread_create(&t, NULL, probe, NULL) == 0)
            pthread_detach(t);
    }
#endif
}

uint32_t bro_relaunch_page(void)
{
    return xbox_GetLaunchDataPage();
}
