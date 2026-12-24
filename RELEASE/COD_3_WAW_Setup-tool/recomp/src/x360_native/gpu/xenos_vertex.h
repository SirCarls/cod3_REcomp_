// x360_native/gpu/xenos_vertex.h - Shared Xbox 360 Xenos packed vertex format decoders.
//
// Pure, deterministic decoders for Xenos vertex attribute formats (DEC3N, UDEC3N, HEND3N,
// DHEN3N, FLOAT16_2, UBYTE4N, SHORT2N) and IW-engine world/model vertices.
#pragma once

#include <cstdint>

#include "xenos_texture.h"

namespace iw::x360::gpu {

class XenosVertex {
 public:
  // Direct3D/Xenos DEC3N: three signed 10-bit normalized components (x in bits 0..9, y 10..19, z 20..29).
  static void UnpackDec3N(uint32_t word, float out[3]);

  // Unsigned 10-bit normalized components [0, 1].
  static void UnpackUDec3N(uint32_t word, float out[3]);

  // Xenos HEND3N: signed 11:11:10 normalized (x bits 0..10, y 11..21, z 22..31).
  static void UnpackHenD3N(uint32_t word, float out[3]);

  // Xenos DHEN3N: signed 10:11:11 normalized (x bits 0..9, y 10..20, z 21..31).
  static void UnpackDHen3N(uint32_t word, float out[3]);

  // IEEE-754 binary16 -> binary32, bit-exact for normals/subnormals; NaN/Inf clamped to +/-65504.0f.
  static float HalfToFloat(uint16_t half);

  // Real Xbox 360 hardware (vupkd3d128, verified bit-exact against 96/96 console oracle 07-d3d.jsonl cases):
  // exponent == 0 flushes half-denormals to signed zero (+/-0.0f); exponent == 31 decodes as extended finite range
  // (65536.0f..131008.0f, no Inf/NaN).
  static float HalfToFloatX360(uint16_t half);

  // Big-endian X360 FLOAT16_2 word: high 16 bits -> out[0], low 16 bits -> out[1].
  static void UnpackHalf2(uint32_t word, float out[2]);

  // Real Xbox 360 hardware FLOAT16_2 (vupkd3d128 type 3): uses HalfToFloatX360.
  static void UnpackHalf2X360(uint32_t word, float out[2]);

  // Complete real Xbox 360 hardware vupkd3d128 instruction (all 7 types, imm 0..27):
  //   type 0 (imm  0.. 3): D3DCOLOR (ARGB8 -> 1.0f + byte*2^-23 in RGBA order)
  //   type 1 (imm  4.. 7): NORMSHORT2 (2x int16 -> 3.0f + s*2^-22, QNaN on -32768; z=0.0f, w=1.0f)
  //   type 2 (imm  8..11): NORMPACKED32 / DEC3N (3x int10 + uint2 -> 3.0f/1.0f biased, QNaN on -512)
  //   type 3 (imm 12..15): FLOAT16_2 (2x X360 half16; z=0.0f, w=1.0f)
  //   type 4 (imm 16..19): NORMSHORT4 (4x int16 -> 3.0f + s*2^-22, QNaN on -32768)
  //   type 5 (imm 20..23): FLOAT16_4 (4x X360 half16)
  //   type 6 (imm 24..27): NORMPACKED64 (3x int20 + uint4 -> 3.0f/1.0f biased)
  // Verified bit-exact against 117,440,512 real Xbox 360 Falcon hardware cases.
  static void Vupkd3d128X360(uint32_t imm, uint32_t vb_w2, uint32_t vb_w3, uint32_t out_lanes[4]);

  // Packed 8-bit unsigned normalized components (MSB = out[0], LSB = out[3]).
  static void UnpackUByte4N(uint32_t word, float out[4]);

  // Signed 16-bit normalized pair (high 16 bits -> out[0], low 16 bits -> out[1]).
  static void UnpackShort2N(uint32_t word, float out[2]);

  // Decodes an IW-engine 44-byte GfxWorldVertex (CoD4/WaW) into 11 floats:
  // [px, py, pz, u, v, lm_u, lm_v, color_bits, nx, ny, nz].
  static void DecodeIwWorldVertex(const PhysicalSpan& phys, uint32_t physical_addr,
                                  float out_corner[11], uint32_t color_override = 0xFFFFFFFFu);

  // Decodes an IW-engine 32-byte GfxPackedVertex (CoD4/WaW) into 11 floats:
  // [px, py, pz, u, v, 0, 0, color_bits, nx, ny, nz].
  static void DecodeIwModelVertex(const PhysicalSpan& phys, uint32_t physical_addr,
                                  float out_corner[11], uint32_t color_override = 0xFFFFFFFFu);
};

}  // namespace iw::x360::gpu
