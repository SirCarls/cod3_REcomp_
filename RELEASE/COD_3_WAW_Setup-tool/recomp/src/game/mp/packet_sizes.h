// cod3mp - [online-tests] 2026-12-22 the sizes a received packet names, compared with what arrived.
// No game in here, so tests/packet_sizes_test.cpp can check it with the system's compiler.
//
// A packet: the size of its protected part (2 bytes), the protected part, and the open part (voice). The protected part
// holds the packet's tag and a row of pieces. A data piece carries one message:
//   piece type (1 byte), flags (1), message type (1), sequence number (2),
//   with flag 2 the size of its protected bytes, with flag 4 the size of its open bytes, then its protected bytes.
// A size below 128 is one byte. A larger one is two: the high seven bits with the top bit set, then the low eight.

#pragma once

#include <cstdint>
#include <optional>

namespace cod3::mp {

// One part of a received packet, read from front to back and never past its end.
class PacketPart {
 public:
  PacketPart(const uint8_t* bytes, uint32_t size, uint32_t position)
      : bytes_(bytes), size_(size), position_(position < size ? position : size) {}

  uint32_t Left() const { return size_ - position_; }

  std::optional<uint8_t> Byte() {
    if (Left() == 0) return std::nullopt;
    return bytes_[position_++];
  }

  // A size in one or two bytes.
  std::optional<uint32_t> PackedSize() {
    const std::optional<uint8_t> first = Byte();
    if (!first || *first < kTwoBytes) return first;
    const std::optional<uint8_t> second = Byte();
    if (!second) return std::nullopt;
    return (*first - kTwoBytes) * 256u + *second;
  }

  bool Skip(uint32_t count) {
    if (count > Left()) return false;
    position_ += count;
    return true;
  }

 private:
  static constexpr uint8_t kTwoBytes = 0x80;

  const uint8_t* bytes_;
  uint32_t size_;
  uint32_t position_;
};

// Says whether a packet holds the protected part it names.
class PacketSize {
 public:
  static bool Fits(PacketPart packet) {
    const std::optional<uint8_t> high = packet.Byte(), low = packet.Byte();
    return high && low && *high * 256u + *low <= packet.Left();
  }
};

// Says whether a data piece holds the bytes it names.
class DataPieceSizes {
 public:
  // `protected_part` stands at the piece's first byte, `open_part` at the first byte no earlier piece has used.
  // Without an open part the piece's open bytes aren't read, so their size doesn't matter.
  static bool Fit(PacketPart protected_part, const std::optional<PacketPart>& open_part) {
    if (!protected_part.Skip(kPieceTypeBytes)) return false;
    const std::optional<uint8_t> flags = protected_part.Byte();
    if (!flags || !protected_part.Skip(kMessageTypeBytes + kSequenceBytes)) return false;
    const std::optional<uint32_t> protected_size = NamedSize(protected_part, *flags & kHasProtectedBytes);
    if (!protected_size) return false;
    const std::optional<uint32_t> open_size = NamedSize(protected_part, *flags & kHasOpenBytes);
    if (!open_size) return false;
    return *protected_size <= protected_part.Left() && (!open_part || *open_size <= open_part->Left());
  }

 private:
  static constexpr uint32_t kPieceTypeBytes = 1, kMessageTypeBytes = 1, kSequenceBytes = 2;
  static constexpr uint8_t kHasProtectedBytes = 2, kHasOpenBytes = 4;

  static std::optional<uint32_t> NamedSize(PacketPart& part, bool named) {
    return named ? part.PackedSize() : std::optional<uint32_t>(0u);
  }
};

}  // namespace cod3::mp
