// cod3mp - [online-tests] 2026-12-22 damaged network packets are refused.
//
// Refuses a packet, or a data piece in it, whose named size doesn't fit in what arrived (packet_sizes.h). The answer is
// the game's own for a packet it can't read: the packet is dropped.

#include "game/mp/packet_sizes.h"

#include <atomic>
#include <cstdint>
#include <optional>

#include <rex/hook.h>
#include <rex/logging.h>

#include "game/guest.h"

namespace cod3::mp {
namespace {

// What the game hands its reader of a data piece: the packet's two parts in its memory, and how far each was read.
struct DataPieceArguments {
  uint32_t protected_bytes, protected_size, protected_position_at;
  uint32_t open_bytes, open_size, open_position_at;  // open_bytes 0: no open part

  bool Fit(uint8_t* base) const {
    return DataPieceSizes::Fit(Part(base, protected_bytes, protected_size, protected_position_at),
                               open_bytes ? std::optional(Part(base, open_bytes, open_size, open_position_at))
                                          : std::nullopt);
  }

 private:
  static PacketPart Part(uint8_t* base, uint32_t bytes, uint32_t size, uint32_t position_at) {
    return PacketPart(guest::Ptr(base, bytes), size, guest::ReadU32(base, position_at));
  }
};

// Tells in the log about the first refused packets only, so that many of them can't fill it.
class RefusedPackets {
 public:
  static void Note(const char* what) {
    static std::atomic<int> told{0};
    if (told.load() >= kMostTold) return;
    const int number = ++told;
    if (number > kMostTold) return;
    REXLOG_WARN("cod3mp: a damaged packet refused: {} names more bytes than arrived{}", what,
                number == kMostTold ? " (further ones aren't told)" : "");
  }

 private:
  static constexpr int kMostTold = 8;
};

}  // namespace
}  // namespace cod3::mp

// bdPacket::deserialize(packet, bytes, size): reads a received packet of any kind.
REX_EXTERN(__imp__sub_821BBE20);
REX_HOOK_RAW(sub_821BBE20) {
  using namespace cod3::mp;
  const uint32_t bytes = ctx.r4.u32, size = ctx.r5.u32;
  if (bytes != 0 && !PacketSize::Fits(PacketPart(cod3::guest::Ptr(base, bytes), size, 0))) {
    RefusedPackets::Note("it");
    ctx.r3.u64 = 0;
    return;
  }
  __imp__sub_821BBE20(ctx, base);
}

// Reads one data piece of a packet (r4 to r9: DataPieceArguments).
REX_EXTERN(__imp__sub_821B9CF0);
REX_HOOK_RAW(sub_821B9CF0) {
  using namespace cod3::mp;
  const DataPieceArguments piece{ctx.r4.u32, ctx.r5.u32, ctx.r6.u32, ctx.r7.u32, ctx.r8.u32, ctx.r9.u32};
  if (!piece.Fit(base)) {
    RefusedPackets::Note("a piece of it");
    ctx.r3.u64 = 0;
    return;
  }
  __imp__sub_821B9CF0(ctx, base);
}
