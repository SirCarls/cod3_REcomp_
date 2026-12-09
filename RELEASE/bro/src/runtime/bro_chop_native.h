/* Big Red One: the game's chop-rounding math done natively (bro_chop_wrappers.c). [waw-decomp/bro1-native1] 2026-12-01
 * Plain C entry points, also used by the bit-exactness test (xplat/tests/bro_chop_native_test.c). */
#ifndef BRO_CHOP_NATIVE_H
#define BRO_CHOP_NATIVE_H

#include <stdint.h>

/* FastSinCos 0x000110F0: out[0] = sine, out[1] = cosine of angle */
void bro_native_fast_sin_cos(float angle, float out[2]);
/* apsSinCos 0x000A06E0: out[0] = sine, out[1] = cosine of angle (the game's polynomial, chop) */
void bro_native_aps_sin_cos(float angle, float out[2]);
/* FxCircleDomain_Generate 0x000A6250: a point on the emitter `self`'s circle into out (x, y, z; w kept) */
void bro_native_fx_circle_domain(uint32_t self, uint32_t out);
/* cdSimpleAlpha_PulseColor 0x00049CD0: rate (xmm1), color (ecx), out (eax), the five stack arguments */
void bro_native_pulse_color(float rate, uint32_t color, uint32_t out, const float args[5]);
/* Water_GetHeight 0x00044EE0: water number, x, y -> the surface height */
float bro_native_water_get_height(uint32_t water, float x, float y);

/* BRO_CHOP_VERIFY=1: both the native math and the game's code under chop run, compared (test runs only) */
int bro_chop_verify_enabled(void);
void bro_chop_verify_note(int which, int differ, const char *what);   /* which: 0 = FastSinCos */
void bro_chop_run_with_mxcsr_chop(void (*steps)(float), float angle);

#endif
