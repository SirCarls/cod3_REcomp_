// cod3 - [native1201] 2026-12-01 captures of real calls for the native rewrites (F-hotspots), replayed off-line.
//
// The host tests feed random worlds to the native code and to the copied generated bodies. This adds real
// inputs: during a run, a sampled call of a rewritten function saves its registers and every guest byte it
// reads (the read set its check mode already knows: the same addresses, enumerated by the function's own
// file) to a capture file. tools: native1201/F-hotspots/src/replay/native_replay.cpp maps those bytes at their
// guest addresses, runs the generated body and the native code on the same image and compares every byte
// either writes. (The method, sampling real calls and comparing a rewrite with the original on them, is the
// one the Big Red One native loader's comparison harness uses; information only, no code: SOURCES-row.md.)
//
// cod3_native_capture = "<function>:<N>:<K>" (empty: off, the default): capture every N-th call of
// <function> (qsort, grass, addmesh, blend, cofactor), at most K of them this run. The file is
// <logs>/native-capture-<function>-<program>.bin (cod3::diag::LogsDir(), userdata/logs, which devrun copies into
// the run folder). Capturing costs a copy of the read set per captured call only; uncaptured calls pay one
// relaxed atomic load.
//
// File: records, each
//   "C3NC" u32 version (1) u32 function u32 program (0 campaign, 1 cod3mp)
//   u32 r1 r3 r4 r5 r6 r7, u64 f1 bits, u32 flush (the FPU flush mode at entry), u32 segments,
//   then per segment: u32 guest address, u32 length, the bytes (guest order).
// Segments are written into the replay image in file order (later ones win where they overlap).

#pragma once

#include <cstdint>

#include <rex/ppc.h>

namespace cod3::native_capture {

enum Func : uint32_t { kQsort = 0, kGrass, kAddMesh, kBlend, kCofactor, kFuncCount };

// True when this call is one to capture (cheap when capturing is off).
bool Want(Func f);

// One captured call: registers at construction, Add() the read set, written when it goes out of scope.
class Record {
 public:
  Record(Func f, const PPCContext& ctx, uint8_t* base);
  ~Record();
  Record(const Record&) = delete;
  Record& operator=(const Record&) = delete;
  // [addr, addr + len) of guest memory as it is now (high view offset applied as the generated code does).
  void Add(uint32_t addr, uint32_t len);
  // A 16-byte block at addr rounded down (what lvx reads).
  void AddBlock(uint32_t addr) { Add(addr & ~0xFu, 16); }

 private:
  struct Impl;
  Impl* impl_;
};

}  // namespace cod3::native_capture
