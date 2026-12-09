/* Big Red One: the console's video-mode questions (TV standard, AV pack, video flags, the EEPROM's video settings)
 * answered from the port's own display settings instead of the Xbox kernel bridge's fixed table.
 *
 * [waw-decomp/bro1-native1] 2026-12-01, NATIVE-PLAN.md WS4 "video mode leftovers"; findings and callers:
 * proof/NATIVE-WS4-VIDEO.md. What the game asks, and where (addresses in the CE default.xbe, names from names.tsv):
 *
 *   XGetVideoFlags 0x001E7EE1 (XAPI). Its only caller is nglSelectVideoMode 0x000649E0 (call at 0x000649EA), which
 *     is already native (bro_ngl_select_video_mode, display.widescreen), so today nothing reaches it. The game's own
 *     body: ExQueryNonVolatileSetting(XC_VIDEO = 8), flags = (value >> 16) & 0x5F, and the HDTV bits (0x0E) cleared
 *     unless XGetAVPack() == 1 (HDTV) and XGetVideoStandard() != 3 (PAL-I). nglSelectVideoMode reads the bits as:
 *     0x01 widescreen (ngl_widescreen 0x00902899), 0x08 480p, 0x02 720p, 0x04 1080i (mode list at 0x007BCD70).
 *     Answered here: 0x08 always (a PC display is progressive), 0x01 with display.widescreen, 0x02 when the target
 *     is 720 lines or more (or the window's own size), 0x04 when display.size is 1080 lines or more; never 0x10
 *     (letterbox) or 0x40 (PAL 60 Hz).
 *   XGetAVPack 0x001EDFDE (XAPI: reads the kernel's HalBootSMCVideoMode, ordinal 356, slot 0x007B31D4, which the
 *     bridge sets to 0 = SCART). Callers: XGetVideoFlags and XGetAudioFlags 0x001FA294 (3 = RF: mono; 6 = composite:
 *     no AC3/DTS bits). Answered here: 1 (HDTV, component), the pack that matches the flags above.
 *   XGetVideoStandard 0x001E75DF (XAPI: byte 1 of ExQueryNonVolatileSetting(0x103 = XC_FACTORY_AV_REGION), which the
 *     bridge left unhandled, so 0). Callers that run: SndSys_InitDevice 0x000CE070 (at 0x000CE188: PAL ->
 *     Movie_SetDropLateFrames(1), byte 0x00920859) and Loc_InitLanguageFromDashboard 0x0030F210 (at 0x0030F259: a
 *     language the game has no index for -> French on PAL, English otherwise); not run: XGetVideoFlags and
 *     0x000644A0 (mode check, no callers). Answered here: 1 (NTSC-M). Kept NTSC on purpose: the frame clock counts
 *     60 vblanks a second (ngl_frame_clock.c, VBLANKS_PER_SECOND) and the game's frame arithmetic turns vblanks into
 *     time at 1/60 s unless nglIsPAL50 0x00064560 (mode type at 0x009028BC == 1, set only by the original
 *     nglSelectVideoMode) says 50; films drop late frames on PAL. Nothing in BRO handles PAL better than NTSC.
 *   ExQueryNonVolatileSetting (kernel ordinal 24; the game calls the import thunk 0x001E6D14, a tail jump through
 *     0x007B2FE0). Every game caller goes through the thunk, so the stand-in sits there. Answered here:
 *       XC_VIDEO (8): the flags above << 16, the console's EEPROM layout (the bridge's 0x00000003 read back as 0 in
 *         XGetVideoFlags' ">> 16", i.e. "no widescreen, no HDTV", the opposite of what its table meant);
 *       XC_FACTORY_AV_REGION (0x103): 0x00400100 (NTSC-M, 60 Hz), so XGetVideoStandard answers 1;
 *       XC_MAX_OS (0xFF, the whole user block XapipQueryTimeZoneInformation reads): the kernel's block, with its
 *         video word (+0x34) set the same as XC_VIDEO;
 *       everything else, XC_LANGUAGE (7) included, goes to the game's own thunk (the kernel bridge) as before:
 *         XGetLanguage 0x001E6F2A is already native (bro_language.c, game.language) and only falls back to index 7
 *         when game.language is empty, where the dashboard's English is the wanted answer; 0x100/0x101/0x102/0xFFFF
 *         are XOnline/XNet's (serial, MAC, online key, the whole EEPROM) and go with WS4's "no network" stand-ins.
 *
 * Not here: AvSetDisplayMode (3), AvSendTVEncoderOption (2), Av{Get,Set}SavedDataAddress (1, 4). Their only callers
 * are D3D8LTCG's (Direct3D_CreateDevice's 0x003ECE70 and 0x003EDAC0, D3DDevice_Swap's 0x003EA970, D3DDevice_Reset,
 * CDevice_FreeFrameBuffers_4, D3DDevice_SetFlickerFilter_0, CMiniport_GetDisplayCapabilities), reached only from NGL
 * code the native renderer replaced; no run log has the bridge's "[AV] SetDisplayMode" line. They go with the lifted
 * D3D code, not with a stand-in.
 *
 * One answer for the whole screen: BRO's single player has one player and one display (no split screen). The answers
 * are read when asked (start-up), from the settings as they are then; nothing here runs per frame, so frame rate
 * and refresh rate don't enter into it (the game's clock follows real time, ngl_frame_clock.c).
 *
 * Sources: the game's own code (disassembly of the CE default.xbe and the lifted C in lift9s/gen: the bit tests
 * above are the game's); names from dev/bro-decomp/bro_sp/names.tsv (CoD2-BRO-Native-Loader symbol list, names
 * only). The XC_* numbering is the kernel's as the bridge already lists it (xboxrecomp kernel.h). */
#include <stdint.h>
#include <stdio.h>

#include "recomp_types.h"
#include "bro_settings.h"
#include "bro_video_mode.h"

void sub_001E6D14_lifted(void);         /* the game's own ExQueryNonVolatileSetting import thunk (to the kernel) */

/* XGetVideoFlags bits, as the game's code tests them (nglSelectVideoMode 0x000649E0, 0x000644A0) */
#define VIDEO_WIDESCREEN    0x01u
#define VIDEO_HDTV_720P     0x02u
#define VIDEO_HDTV_1080I    0x04u
#define VIDEO_HDTV_480P     0x08u
#define VIDEO_FLAGS_SHIFT   16          /* XC_VIDEO keeps them in its high word (XGetVideoFlags: >> 16, & 0x5F) */

#define AV_PACK_HDTV        1u          /* XGetVideoFlags keeps the HDTV bits only for pack 1 */
#define VIDEO_STANDARD_NTSC_M 1u        /* 3 would be PAL-I (the game's "cmp eax, 3" checks) */
#define AV_REGION_NTSC_M_60HZ 0x00400100u /* XC_FACTORY_AV_REGION: 60 Hz (0x00400000) | standard in byte 1 */

#define XC_VIDEO            0x08u
#define XC_MAX_OS           0xFFu
#define XC_FACTORY_AV_REGION 0x103u
#define XC_MAX_OS_VIDEO     0x34u       /* XC_VIDEO's word in the XC_MAX_OS block */
#define REG_DWORD           4u
#define STATUS_SUCCESS      0x00000000u
#define STATUS_BUFFER_TOO_SMALL 0xC0000023u

/* The target's height: display.size's when one is chosen, else 0 (the window's own size). The same setting ngl_present
 * reads; once res-fix rev 4 lands, bro_display_size() (bro_display_size.h) replaces this parse. */
static unsigned chosen_height(void)
{
    const char *text = bro_setting_text("display.size", "BRO_VK_SIZE");
    unsigned w = 0, h = 0;

    if (text && sscanf(text, "%u%*[xX]%u", &w, &h) == 2 && w >= 64 && h >= 48 && w <= 7680 && h <= 4320)
        return h;
    return 0;
}

uint32_t bro_video_flags(void)
{
    const unsigned height = chosen_height();
    uint32_t flags = VIDEO_HDTV_480P;

    if (bro_setting_bool("display.widescreen", "BRO_WIDESCREEN", 0))
        flags |= VIDEO_WIDESCREEN;
    if (!height || height >= 720)
        flags |= VIDEO_HDTV_720P;
    if (height >= 1080)
        flags |= VIDEO_HDTV_1080I;
    return flags;
}

uint32_t bro_x_get_video_flags(void)
{
    return bro_video_flags();
}

uint32_t bro_x_get_av_pack(void)
{
    return AV_PACK_HDTV;
}

uint32_t bro_x_get_video_standard(void)
{
    return VIDEO_STANDARD_NTSC_M;
}

/* One DWORD setting into the caller's buffers, as the kernel does: the type and the length written when asked for,
 * STATUS_BUFFER_TOO_SMALL when the value doesn't fit. */
static uint32_t answer_dword(uint32_t value, uint32_t type_va, uint32_t value_va, uint32_t length, uint32_t result_va)
{
    if (type_va)
        MEM32(type_va) = REG_DWORD;
    if (result_va)
        MEM32(result_va) = 4u;
    if (length < 4u)
        return STATUS_BUFFER_TOO_SMALL;
    MEM32(value_va) = value;
    return STATUS_SUCCESS;
}

/* ExQueryNonVolatileSetting thunk 0x001E6D14: stdcall (ValueIndex, Type*, Value*, ValueLength, ResultLength*),
 * status in eax, "ret 20". Arguments are read from the guest stack (return address at esp). */
void bro_ex_query_non_volatile_setting(void)
{
    const uint32_t index = MEM32(g_esp + 4), type_va = MEM32(g_esp + 8), value_va = MEM32(g_esp + 12);
    const uint32_t length = MEM32(g_esp + 16), result_va = MEM32(g_esp + 20);

    if (value_va && (index == XC_VIDEO || index == XC_FACTORY_AV_REGION)) {
        const uint32_t value = index == XC_VIDEO ? bro_video_flags() << VIDEO_FLAGS_SHIFT : AV_REGION_NTSC_M_60HZ;

        g_eax = answer_dword(value, type_va, value_va, length, result_va);
        g_esp += 24u;
        return;
    }
    sub_001E6D14_lifted();              /* pops the arguments and sets eax itself (the kernel's stdcall) */
    if (index == XC_MAX_OS && value_va && g_eax == STATUS_SUCCESS && length >= XC_MAX_OS_VIDEO + 4u)
        MEM32(value_va + XC_MAX_OS_VIDEO) = bro_video_flags() << VIDEO_FLAGS_SHIFT;
}
