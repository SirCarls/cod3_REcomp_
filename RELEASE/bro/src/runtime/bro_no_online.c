/* [waw-decomp/bro1-native1] 2026-12-01 WS4 (proof/NATIVE-PLAN.md, proof/NATIVE-WS4-ONLINE.md): no USB stack and no
 * network, said natively, so none of the Xbox's USB (XPP), XNet or XOnline library code starts in the campaign.
 *
 * Why. The game's pads are answered natively at XAPI's level (bro_pad.c: XGetDevices, XGetDeviceChanges, XInput*),
 * and Xbox Live is gone, yet the lifted libraries still started at boot: XInitDevices built the USB device tree,
 * connected the host controller's interrupt (KeConnectInterrupt vector 1 from HCD_NewHostController 0x007AABD6) and
 * spun on its zeroed registers; Live_Init's XOnlineStartup ran WSAStartup -> XnInit, which brought up XNet's NIC
 * (CXnNic_NicInit 0x003A0D42: interrupt vector 0, PhyInitialize, PhyGetLinkState "link up", stalls on the zeroed
 * NIC aperture). Nothing the campaign does needs either; both were emulated hardware nobody reads.
 *
 * What each answers (the game's calling convention kept: arguments on the guest stack, the original's "ret N"; ebx,
 * esi, edi and ebp are never touched, which is all the callers rely on):
 *
 *   XInitDevices 0x007AA976 (stdcall, 2 args, ret 8, void; one caller: IN_PadInit 0x00055D10 through the thunk
 *     0x007AC24B, with (0, NULL)): does nothing. The USB stack's state (the device tree at 0x009267C8, the host
 *     controller, the class drivers at 0x007A9EB4) is read only by XPP's own code; the native pad never reads it, and
 *     the save code's memory-unit calls are gated by XGetDevices (native: no memory unit), so XMountMUA / XUnmountMU /
 *     XReadMUMetaData don't run. XPeekDevices (lifted, reached by the Live UI) reads the device type's bitmaps, which
 *     stay zero, as they did before (the lifted stack never saw a device).
 *
 *   XOnlineStartup 0x0037A3E0 (stdcall, 1 arg, ret 4, HRESULT): 0x8007276B, HRESULT_FROM_WIN32(WSASYSNOTREADY), the
 *     answer the game's own code gives when WSAStartup fails with that error (0x0037A432: 0x80070000 | last error).
 *     The library's object pointer (0x00921640) stays 0, and every XOnline call then takes the library's own
 *     "not started" path (each wrapper loads 0x00921640 and the method returns 0x80150005, or 0/FALSE, for 0).
 *     Both callers (Live_Init 0x00224A50 and 0x00223B30) ignore the result.
 *
 *   XOnlineGetUsers 0x00379E96 (stdcall, 2 args, ret 8, HRESULT): S_OK and no accounts (the 0x700-byte user array
 *     zeroed and the count 0, as the original does before it looks). Needed because of the line above: its only
 *     caller, UIX's CLiveEngine_UpdateLocalUserList 0x000D382F, fails on a failing HRESULT, which fails
 *     CLiveEngine_CreateEngine and UIXCreateLiveEngine, and Live_Init then uses an engine pointer that was never
 *     written (CLiveEngine_SetUIPlugin 0x000D3ED9). "No accounts on this console" is the true offline answer.
 *
 *   XOnlineCleanup 0x0037A4DD (stdcall, no args, ret, HRESULT): 0x80150005, what the original answers when XOnline
 *     isn't started (0x0037A50A). Caller: CLiveEngine_Reboot 0x000D292F.
 *
 *   WSAStartup 0x0039A248 (stdcall, 2 args, ret 8, int): WSASYSNOTREADY (10091), the WSADATA left alone. Its only
 *     caller is XOnlineStartup (above), so this is never reached; it is here so nothing can start XNet (XnInit
 *     0x0039A042 has no other caller). It doesn't set XAPI's last error: nothing reads it any more.
 *
 *   XNetGetEthernetLinkStatus 0x000DF37C (stdcall, no args, ret, DWORD): 0, no link (XNET_ETHERNET_LINK_ACTIVE, bit 0,
 *     clear; the original returns 0 whenever PhyGetLinkState's bit 0 is clear). Callers: the Live UI's cable check
 *     (CLiveEngine_CheckCableDisconnected 0x000D2AA6) and XOnlineLogon; the Live screens say the cable is out
 *     instead of trying to connect. The original called PhyInitialize / PhyGetLinkState (kernel 253 / 252); now the
 *     game never calls either.
 *
 * Voice (XVOICE): not replaced. XHVEngineCreate 0x000E09B4 is reached only through Voice_InitEngine 0x00223480, from
 * Live_HandleExit 0x002235E0 after the Live UI exits with a signed-in result, which XOnlineLogon (0x80150005 now)
 * can't give. Voice_InitEngine doesn't test XHVEngineCreate's result, so a failing stand-in there would be worse than
 * the unreachable lifted code; Live_Frame's voice work is skipped while the engine pointer (+0x4434) is 0.
 *
 * BRO_NO_ONLINE=0: the game's own code for all six (sub_*_lifted), for A/B runs only.
 *
 * Sources: the game's own code (recompiled C of the CE default.xbe, lift9s/gen), the names in
 * dev/bro-decomp/bro_sp/names.tsv, the Winsock error numbers (WSASYSNOTREADY 10091, WSANOTINITIALISED 10093, which
 * the game's XNet itself returns at 0x00399E84). No outside code. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "recomp_types.h"           /* g_eax, g_esp, MEM32 */

#define S_OK                        0x00000000u
#define WSASYSNOTREADY              10091u          /* WSAStartup: the network subsystem isn't ready */
#define HRESULT_NO_NETWORK          (0x80070000u | WSASYSNOTREADY)     /* HRESULT_FROM_WIN32(WSASYSNOTREADY) */
#define XONLINE_NOT_STARTED         0x80150005u     /* what the game's XOnline answers while it isn't started */
#define XNET_NO_LINK                0u              /* no XNET_ETHERNET_LINK_* bit: no cable, no speed, no duplex */

#define XONLINE_USER_ARRAY_BYTES    0x700u          /* what XOnlineGetUsers clears (0x1C0 dwords, 16 users x 0x70) */

/* The game's own functions (the recompiler's names for them once the rows are stand-ins), for BRO_NO_ONLINE=0. */
void sub_007AA976_lifted(void);     /* XInitDevices */
void sub_0037A3E0_lifted(void);     /* XOnlineStartup */
void sub_00379E96_lifted(void);     /* XOnlineGetUsers */
void sub_0037A4DD_lifted(void);     /* XOnlineCleanup */
void sub_0039A248_lifted(void);     /* WSAStartup */
void sub_000DF37C_lifted(void);     /* XNetGetEthernetLinkStatus */

/* The native entry points the stand-in rows name (proposed_rows_no_online.tsv). */
void bro_x_init_devices(void);
void bro_xonline_startup(void);
void bro_xonline_get_users(void);
void bro_xonline_cleanup(void);
void bro_wsa_startup(void);
void bro_xnet_get_ethernet_link_status(void);

/* The answers with typed arguments (what a "typed" row would call). */
void bro_no_usb_init_devices(uint32_t prealloc_count, uint32_t prealloc_types);
uint32_t bro_no_online_startup(uint32_t startup_params);
uint32_t bro_no_online_get_users(uint32_t users, uint32_t user_count);
uint32_t bro_no_online_cleanup(void);
uint32_t bro_no_online_wsa_startup(uint32_t version_requested, uint32_t wsa_data);
uint32_t bro_no_online_link_status(void);

/* ---- the answers, as plain C (typed rows can call these directly once WS6 moves the table to them) ---------------- */

void bro_no_usb_init_devices(uint32_t prealloc_count, uint32_t prealloc_types)
{
    (void)prealloc_count;       /* the game passes 0 and NULL: no device memory preallocated */
    (void)prealloc_types;
}

uint32_t bro_no_online_startup(uint32_t startup_params)
{
    (void)startup_params;       /* both callers pass NULL */
    return HRESULT_NO_NETWORK;
}

uint32_t bro_no_online_get_users(uint32_t users, uint32_t user_count)
{
    for (uint32_t offset = 0; users && offset < XONLINE_USER_ARRAY_BYTES; offset += 4u)
        MEM32(users + offset) = 0;
    if (user_count)
        MEM32(user_count) = 0;
    return S_OK;
}

uint32_t bro_no_online_cleanup(void)
{
    return XONLINE_NOT_STARTED;
}

uint32_t bro_no_online_wsa_startup(uint32_t version_requested, uint32_t wsa_data)
{
    (void)version_requested;    /* 0x0200 from XOnlineStartup */
    (void)wsa_data;             /* Winsock leaves WSADATA unspecified on failure */
    return WSASYSNOTREADY;
}

uint32_t bro_no_online_link_status(void)
{
    return XNET_NO_LINK;
}

/* ---- the switch and a one-line note per function the first time it answers ---------------------------------------- */

static int no_online_on = -1;

static int no_online_enabled(void)
{
    if (no_online_on < 0) {
        const char *setting = getenv("BRO_NO_ONLINE");

        no_online_on = !(setting && setting[0] == '0');
        if (!no_online_on)
            fprintf(stderr, "[online] BRO_NO_ONLINE=0: the game's own USB, XNet and XOnline start-up code runs\n");
    }
    return no_online_on;
}

static void note_once(int *noted, const char *text)
{
    if (!*noted) {
        *noted = 1;
        fprintf(stderr, "[online] %s\n", text);
    }
}

/* ---- the stand-in entry points: the game's stack and registers -------------------------------------------------- */

/* XInitDevices(DWORD dwPreallocTypeCount, PXDEVICE_PREALLOC_TYPE PreallocTypes): ret 8, nothing returned. */
void bro_x_init_devices(void)
{
    static int noted;

    if (!no_online_enabled()) {
        sub_007AA976_lifted();
        return;
    }
    bro_no_usb_init_devices(MEM32(g_esp + 4u), MEM32(g_esp + 8u));
    note_once(&noted, "XInitDevices: no USB stack (the pads are native, bro_pad.c)");
    g_esp += 12u;
}

/* XOnlineStartup(PXONLINE_STARTUP_PARAMS pxosp): ret 4, HRESULT in eax. */
void bro_xonline_startup(void)
{
    static int noted;

    if (!no_online_enabled()) {
        sub_0037A3E0_lifted();
        return;
    }
    g_eax = bro_no_online_startup(MEM32(g_esp + 4u));
    note_once(&noted, "XOnlineStartup: no network (0x8007276B); XNet and XOnline stay stopped");
    g_esp += 8u;
}

/* XOnlineGetUsers(PXONLINE_USER pUsers, DWORD *pdwUsers): ret 8, HRESULT in eax. */
void bro_xonline_get_users(void)
{
    static int noted;

    if (!no_online_enabled()) {
        sub_00379E96_lifted();
        return;
    }
    g_eax = bro_no_online_get_users(MEM32(g_esp + 4u), MEM32(g_esp + 8u));
    note_once(&noted, "XOnlineGetUsers: no accounts");
    g_esp += 12u;
}

/* XOnlineCleanup(void): ret, HRESULT in eax. */
void bro_xonline_cleanup(void)
{
    if (!no_online_enabled()) {
        sub_0037A4DD_lifted();
        return;
    }
    g_eax = bro_no_online_cleanup();
    g_esp += 4u;
}

/* WSAStartup(WORD wVersionRequested, LPWSADATA lpWSAData): ret 8, the error number in eax. */
void bro_wsa_startup(void)
{
    static int noted;

    if (!no_online_enabled()) {
        sub_0039A248_lifted();
        return;
    }
    g_eax = bro_no_online_wsa_startup(MEM32(g_esp + 4u) & 0xFFFFu, MEM32(g_esp + 8u));
    note_once(&noted, "WSAStartup: WSASYSNOTREADY");
    g_esp += 12u;
}

/* XNetGetEthernetLinkStatus(void): ret, the XNET_ETHERNET_LINK_* bits in eax. */
void bro_xnet_get_ethernet_link_status(void)
{
    static int noted;

    if (!no_online_enabled()) {
        sub_000DF37C_lifted();
        return;
    }
    g_eax = bro_no_online_link_status();
    note_once(&noted, "XNetGetEthernetLinkStatus: no link");
    g_esp += 4u;
}
