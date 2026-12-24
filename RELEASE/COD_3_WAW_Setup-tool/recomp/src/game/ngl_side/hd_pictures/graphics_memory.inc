// ngl_side/hd_pictures/graphics_memory.inc: how much of the graphics card's memory HD pictures may fill.
// Not compiled on its own: ngl_side.cpp includes it before hd_pictures.inc.

namespace cod3::ngl_side {
namespace {

#if defined(COD3_NGL_VK)

rex::ui::Presenter* WindowPresenter(const rex::ui::vulkan::VulkanDevice*& device);  // 23_shadows_and_painter.inc

// Says how much of the graphics card's memory HD pictures may fill. Read once from the window's Vulkan device.
// Drawing thread.
class GraphicsMemory {
 public:
  // A quarter of the card's own memory, and no more than the packs' largest level needs.
  static uint64_t RoomForHdPictures() {
    static uint64_t room = 0;
    if (!room) {
      const uint64_t own = LargestOwnHeap();
      if (!own) return kMost;  // no Vulkan window (yet)
      room = std::min(kMost, own / 4);
      REXLOG_INFO("cod3: ngl side: HD pictures may take {} MB of the graphics card's {} MB", room >> 20, own >> 20);
    }
    return room;
  }

 private:
  static constexpr uint64_t kMost = uint64_t{1536} << 20;

  // Of memory that is the graphics card's own; with graphics on the processor, the part of the PC's that it may use.
  static uint64_t LargestOwnHeap() {
    const rex::ui::vulkan::VulkanDevice* device = nullptr;
    WindowPresenter(device);
    if (!device) return 0;
    VkPhysicalDeviceMemoryProperties memory{};
    device->vulkan_instance()->functions().vkGetPhysicalDeviceMemoryProperties(device->physical_device(), &memory);
    uint64_t largest = 0;
    for (uint32_t heap = 0; heap < memory.memoryHeapCount; ++heap) {
      if (memory.memoryHeaps[heap].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)
        largest = std::max<uint64_t>(largest, memory.memoryHeaps[heap].size);
    }
    return largest;
  }
};

#endif  // COD3_NGL_VK

}  // namespace
}  // namespace cod3::ngl_side
