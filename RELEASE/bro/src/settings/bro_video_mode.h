/* [waw-decomp/bro1-native1] 2026-12-01 Big Red One: the console's video-mode questions answered from the port's display
 * settings (bro_video_mode.c; proof/NATIVE-WS4-VIDEO.md). */
#pragma once
#include <stdint.h>

/* XGetVideoFlags' bits for the port's display: 0x08 480p always, 0x01 display.widescreen, 0x02 720p, 0x04 1080i. */
uint32_t bro_video_flags(void);

/* Typed stand-ins (no arguments, the answer in eax): XGetVideoFlags 0x001E7EE1, XGetAVPack 0x001EDFDE (1, HDTV),
 * XGetVideoStandard 0x001E75DF (1, NTSC-M). */
uint32_t bro_x_get_video_flags(void);
uint32_t bro_x_get_av_pack(void);
uint32_t bro_x_get_video_standard(void);

/* Native stand-in for the ExQueryNonVolatileSetting import thunk 0x001E6D14 (reads the guest stack, pops 24). */
void bro_ex_query_non_volatile_setting(void);
