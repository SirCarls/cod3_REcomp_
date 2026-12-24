#include "d3d_no_hardware.h"

#include "../guest_mem.h"

namespace iw::x360::gpu {
namespace {

bool ValidDeviceAddress(uint32_t addr) {
  return addr >= 0x00010000u && addr <= 0xFFF00000u;
}

}  // namespace

bool D3dNoHardware::OnRingInit(uint8_t* base, uint32_t device_addr, bool clear_deferred) {
  if (!base || !layout_.valid() || !ValidDeviceAddress(device_addr)) return false;

  const uint32_t flags_addr = device_addr + layout_.bypass_byte_offset;
  const uint8_t flags = iw::gm::LdU8(base, flags_addr);
  if ((flags & layout_.bypass_mask) != 0) {
    already_bypassed_.fetch_add(1, std::memory_order_relaxed);
  }
  iw::gm::StU8(base, flags_addr, static_cast<uint8_t>(flags | layout_.bypass_mask));

  const uint32_t pix = iw::gm::LdU32(base, device_addr + layout_.pix_capture_offset);
  if (pix != 0) {
    pix_detected_.fetch_add(1, std::memory_order_relaxed);
  }

  if (clear_deferred) {
    const uint32_t deferred_addr = device_addr + layout_.deferred_submits_offset;
    if (iw::gm::LdU32(base, deferred_addr) != 0) {
      iw::gm::StU32(base, deferred_addr, 0u);
      deferred_cleared_.fetch_add(1, std::memory_order_relaxed);
    }
  }

  ring_inits_.fetch_add(1, std::memory_order_relaxed);
  return true;
}

bool D3dNoHardware::OnUnloadFence(uint8_t* base, uint32_t device_addr) {
  if (!base || !layout_.valid() || !ValidDeviceAddress(device_addr)) return false;

  const uint32_t next_fence = iw::gm::LdU32(base, device_addr + layout_.next_fence_offset);
  const uint32_t wb_ptr = iw::gm::LdU32(base, device_addr + layout_.writeback_offset);
  if (ValidDeviceAddress(wb_ptr)) {
    const uint32_t wb_fence = iw::gm::LdU32(base, wb_ptr);
    if (wb_fence != next_fence) {
      iw::gm::StU32(base, wb_ptr, next_fence);
    }
  }

  const uint32_t deferred_addr = device_addr + layout_.deferred_submits_offset;
  if (iw::gm::LdU32(base, deferred_addr) != 0) {
    iw::gm::StU32(base, deferred_addr, 0u);
    deferred_cleared_.fetch_add(1, std::memory_order_relaxed);
  }

  unload_fences_.fetch_add(1, std::memory_order_relaxed);
  return true;
}

FenceSnapshot D3dNoHardware::Snapshot(const uint8_t* base, uint32_t device_addr) const {
  FenceSnapshot snap;
  if (!base || !layout_.valid() || !ValidDeviceAddress(device_addr)) return snap;

  snap.readable = true;
  snap.bypass_active = (iw::gm::LdU8(base, device_addr + layout_.bypass_byte_offset) & layout_.bypass_mask) != 0;
  snap.writeback_ptr = iw::gm::LdU32(base, device_addr + layout_.writeback_offset);
  if (ValidDeviceAddress(snap.writeback_ptr)) {
    snap.writeback_fence = iw::gm::LdU32(base, snap.writeback_ptr);
  }
  snap.next_fence = iw::gm::LdU32(base, device_addr + layout_.next_fence_offset);
  snap.deferred_submits = iw::gm::LdU32(base, device_addr + layout_.deferred_submits_offset);
  snap.pix_capture = iw::gm::LdU32(base, device_addr + layout_.pix_capture_offset);
  return snap;
}

BypassStats D3dNoHardware::stats() const {
  BypassStats s;
  s.ring_inits = ring_inits_.load(std::memory_order_relaxed);
  s.already_bypassed = already_bypassed_.load(std::memory_order_relaxed);
  s.pix_detected = pix_detected_.load(std::memory_order_relaxed);
  s.unload_fences = unload_fences_.load(std::memory_order_relaxed);
  s.deferred_cleared = deferred_cleared_.load(std::memory_order_relaxed);
  return s;
}

}  // namespace iw::x360::gpu
