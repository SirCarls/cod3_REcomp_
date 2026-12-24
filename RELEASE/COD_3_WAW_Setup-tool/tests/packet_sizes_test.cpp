// Tests game/mp/packet_sizes.h: packets and data pieces that are whole, cut short, or name more than arrived.
// [online-tests] 2026-12-22

#include <cstdint>
#include <string>
#include <vector>

#include "checks.h"
#include "game/mp/packet_sizes.h"

namespace {

using cod3::mp::DataPieceSizes;
using cod3::mp::PacketPart;
using cod3::mp::PacketSize;
using Bytes = std::vector<uint8_t>;

// A data piece as the game writes it, with the sizes it names free to choose.
struct DataPiece {
  uint8_t flags = 0;
  uint32_t named_protected = 0, named_open = 0;
  uint32_t real_protected = 0;

  static DataPiece Whole(uint32_t protected_size, uint32_t open_size) {
    return {static_cast<uint8_t>((protected_size ? 2 : 0) | (open_size ? 4 : 0)), protected_size, open_size,
            protected_size};
  }

  Bytes Written() const {
    Bytes out{2, flags, 0x23, 0x12, 0x34};
    if (flags & 2) AddSize(out, named_protected);
    if (flags & 4) AddSize(out, named_open);
    out.insert(out.end(), real_protected, 0xAB);
    return out;
  }

 private:
  static void AddSize(Bytes& out, uint32_t size) {
    if (size >= 128) out.push_back(static_cast<uint8_t>(0x80 | (size >> 8)));
    out.push_back(static_cast<uint8_t>(size));
  }
};

class PacketSizesTest {
 public:
  int Run() {
    WholePieces();
    CutShort();
    NamingTooMuch();
    AfterOtherPieces();
    WithoutAnOpenPart();
    FullPackets();
    PacketsNamingTooMuch();
    return checks_.Report();
  }

 private:
  static bool Fit(const Bytes& protected_part, uint32_t position, uint32_t open_size, uint32_t open_position = 0) {
    const Bytes open(open_size, 0xCD);
    return DataPieceSizes::Fit(PacketPart(protected_part.data(), static_cast<uint32_t>(protected_part.size()), position),
                               PacketPart(open.data(), open_size, open_position));
  }

  void WholePieces() {
    for (const uint32_t size : {0u, 1u, 127u, 128u, 255u, 256u, 1290u})
      for (const uint32_t open : {0u, 1u, 127u, 128u, 700u})
        checks_.That(Fit(DataPiece::Whole(size, open).Written(), 0, open),
                     "a whole piece of " + std::to_string(size) + " and " + std::to_string(open) + " bytes fits");
  }

  // Every shorter part of a whole piece, down to nothing.
  void CutShort() {
    for (const uint32_t size : {1u, 127u, 128u, 300u}) {
      const Bytes whole = DataPiece::Whole(size, 20).Written();
      for (size_t length = 0; length < whole.size(); ++length)
        checks_.That(!Fit(Bytes(whole.begin(), whole.begin() + length), 0, 20),
                     "a piece of " + std::to_string(size) + " bytes cut to " + std::to_string(length) + " is refused");
      checks_.That(!Fit(whole, 0, 19), "an open part one byte short is refused");
      checks_.That(!Fit(whole, 0, 0), "a missing open part is refused");
    }
  }

  void NamingTooMuch() {
    for (const uint32_t real : {0u, 5u, 200u})
      for (const uint32_t named : {real + 1, 1304u, 32767u}) {
        checks_.That(!Fit(DataPiece{2, named, 0, real}.Written(), 0, 0),
                     std::to_string(real) + " bytes named as " + std::to_string(named) + " are refused");
        checks_.That(!Fit(DataPiece{4, 0, named, 0}.Written(), 0, real),
                     std::to_string(real) + " open bytes named as " + std::to_string(named) + " are refused");
      }
  }

  void AfterOtherPieces() {
    const Bytes first = DataPiece::Whole(10, 30).Written(), second = DataPiece::Whole(140, 12).Written();
    Bytes both = first;
    both.insert(both.end(), second.begin(), second.end());
    const auto start = static_cast<uint32_t>(first.size());
    checks_.That(Fit(both, 0, 42) && Fit(both, start, 42, 30), "two pieces in one packet both fit");
    checks_.That(!Fit(both, start, 41, 30), "the second piece's open bytes start after the first's");
    checks_.That(!Fit(both, start, 42, 31), "open bytes already used don't count");
    checks_.That(!Fit(both, static_cast<uint32_t>(both.size()), 42), "a piece at the packet's end is refused");
    checks_.That(!Fit(both, 0xFFFFFFFFu, 42), "a place past the packet is refused");
  }

  // The game's second way to its reader gives it no open part, and then doesn't read the piece's open bytes.
  void WithoutAnOpenPart() {
    const Bytes whole = DataPiece::Whole(140, 200).Written();
    const auto size = static_cast<uint32_t>(whole.size());
    checks_.That(DataPieceSizes::Fit(PacketPart(whole.data(), size, 0), std::nullopt),
                 "open bytes don't matter where no open part is read");
    checks_.That(!DataPieceSizes::Fit(PacketPart(whole.data(), size - 1, 0), std::nullopt),
                 "protected bytes matter there too");
  }

  // The largest packet the game receives, filled to the last byte, its one piece with two-byte sizes in both parts.
  void FullPackets() {
    constexpr uint32_t kSizeBytes = 2, kTagBytes = 4, kPieceHead = 5 + 2 + 2;
    for (const uint32_t open : {128u, 129u, 255u, 256u, 640u, 1161u}) {
      const uint32_t protected_bytes = kLargestPacket - kSizeBytes - kTagBytes - kPieceHead - open;
      const Bytes piece = DataPiece::Whole(protected_bytes, open).Written();
      const auto protected_part = static_cast<uint32_t>(kTagBytes + piece.size());
      Bytes packet{static_cast<uint8_t>(protected_part >> 8), static_cast<uint8_t>(protected_part), 1, 2, 3, 4};
      packet.insert(packet.end(), piece.begin(), piece.end());
      packet.insert(packet.end(), open, 0xCD);
      const std::string name = "a full packet with " + std::to_string(protected_bytes) + " and " + std::to_string(open);
      checks_.That(packet.size() == kLargestPacket && protected_bytes >= 128, name + " is built as meant");
      checks_.That(PacketSize::Fits(PacketPart(packet.data(), kLargestPacket, 0)), name + " bytes fits");
      const uint8_t* start = packet.data() + kSizeBytes;
      const PacketPart open_part(start + protected_part, kLargestPacket - kSizeBytes - protected_part, 0);
      checks_.That(DataPieceSizes::Fit(PacketPart(start, protected_part, kTagBytes), open_part), name + ": its piece fits");
    }
  }

  void PacketsNamingTooMuch() {
    const Bytes packet(kLargestPacket, 0);
    const auto fits = [&](uint32_t named, uint32_t arrived) {
      Bytes bytes = packet;
      bytes[0] = static_cast<uint8_t>(named >> 8);
      bytes[1] = static_cast<uint8_t>(named);
      return PacketSize::Fits(PacketPart(bytes.data(), arrived, 0));
    };
    for (const uint32_t arrived : {2u, 7u, 100u, kLargestPacket}) {
      checks_.That(fits(arrived - 2, arrived) && fits(0, arrived), "a packet that names what arrived, or less, fits");
      for (const uint32_t named : {arrived - 1, arrived, 1305u, 65535u})
        checks_.That(!fits(named, arrived), std::to_string(arrived) + " bytes naming " + std::to_string(named) + " are refused");
    }
    checks_.That(!fits(0, 0) && !fits(0, 1), "a packet without its size is refused");
  }

  static constexpr uint32_t kLargestPacket = 1304;  // the game's buffer for one

  Checks checks_{"packet_sizes"};
};

}  // namespace

int main() { return PacketSizesTest().Run(); }
