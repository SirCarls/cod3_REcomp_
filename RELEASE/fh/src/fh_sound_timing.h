/* [fh-native] 2026-12-01: fh_d3d.h includes this name; it now brings the native answers that have no other
 * header there: the DirectSound mixer (fh_sound.h, which replaced fh_sound_timing.c) and the D3D census fills
 * (fh_d3d_native.h). */
#pragma once
#include "fh_sound.h"
#include "fh_d3d_native.h"
