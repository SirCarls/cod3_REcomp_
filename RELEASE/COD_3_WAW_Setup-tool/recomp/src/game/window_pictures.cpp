#include "game/window_pictures.h"

#include <algorithm>
#include <chrono>
#include <utility>

#include <rex/ui/vulkan/util.h>

namespace presenting {

namespace vulkan = rex::ui::vulkan;
using vulkan::VulkanPresenter;

namespace {

// A GPU that hasn't finished a copy by now is lost; the presenter finds that out and restarts it.
constexpr uint64_t kGpuLostNs = 2'000'000'000;

bool SameSize(const WindowPictures::Size& a, const WindowPictures::Size& b) {
  return a.width == b.width && a.height == b.height;
}

VkImageMemoryBarrier LayoutChange(VkImage image, VkImageLayout from, VkImageLayout to, VkAccessFlags from_access,
                                  VkAccessFlags to_access) {
  VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
  barrier.srcAccessMask = from_access;
  barrier.dstAccessMask = to_access;
  barrier.oldLayout = from;
  barrier.newLayout = to;
  barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
  barrier.image = image;
  barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  return barrier;
}

}  // namespace

std::mutex WindowPictures::observed_mutex_;
WindowPictures* WindowPictures::observed_ = nullptr;

std::unique_ptr<WindowPictures> WindowPictures::Create(rex::ui::Presenter* presenter,
                                                       const vulkan::VulkanDevice* device, int images,
                                                       ShownObserver observer) {
  std::unique_ptr<WindowPictures> pictures(new WindowPictures(presenter, device, std::move(observer)));
  if (!pictures->CreateSlots(images)) return nullptr;
  WindowPictures* const self = pictures.get();
  self->painter_ = std::make_unique<PicturePainter>(images, [self](const Picture& picture) { self->Show(picture); });
  if (self->observer_) {
    std::lock_guard<std::mutex> lock(observed_mutex_);
    observed_ = self;
    presenter->SetGuestOutputPaintObserver(&WindowPictures::OnPainted);
  }
  return pictures;
}

WindowPictures::WindowPictures(rex::ui::Presenter* presenter, const vulkan::VulkanDevice* device,
                               ShownObserver observer)
    : presenter_(presenter), device_(device), observer_(std::move(observer)) {}

WindowPictures::~WindowPictures() {
  Stop();
  const auto& dfn = device_->functions();
  if (queue_reached_) WaitForQueue();
  for (Slot& slot : slots_) {
    DestroyImage(slot);
    DestroyUpload(slot);
    dfn.vkDestroyFence(device_->device(), slot.copied, nullptr);
  }
  dfn.vkDestroyFence(device_->device(), queue_reached_, nullptr);
  dfn.vkDestroyCommandPool(device_->device(), pool_, nullptr);
}

void WindowPictures::Stop() {
  if (painter_) painter_->Stop();
  std::lock_guard<std::mutex> lock(observed_mutex_);
  if (observed_ != this) return;
  presenter_->SetGuestOutputPaintObserver(nullptr);
  observed_ = nullptr;
}

// --- the drawing thread -------------------------------------------------------------------------------------------

WindowPictures::HandOver WindowPictures::HandDrawn(const Size& size, const Times& times, const DrawPicture& draw) {
  const std::optional<int> image = painter_->TakeFreeImage();
  if (!image) return HandOver::kLeftOut;
  Slot& slot = slots_[static_cast<size_t>(*image)];
  // Its last use: drawn into, then copied from (or never copied, when its picture was left out)
  const VkPipelineStageFlags after =
      VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT;
  if (!FitSlot(slot, size, false) || !draw(slot.image, slot.view, slot.image_used ? after : 0)) {
    painter_->GiveBack(*image);
    return HandOver::kFailed;
  }
  slot.image_used = true;
  slot.from_pixels = false;
  HandSlot(*image, times);
  return HandOver::kHanded;
}

WindowPictures::HandOver WindowPictures::HandPixels(const Size& size, const Times& times, const WritePixels& write) {
  const std::optional<int> image = painter_->TakeFreeImage();
  if (!image) return HandOver::kLeftOut;
  Slot& slot = slots_[static_cast<size_t>(*image)];
  // The GPU reads the upload buffer until the slot's last copy is done
  if (!WaitForCopy(slot) || !FitSlot(slot, size, true)) {
    painter_->GiveBack(*image);
    return HandOver::kFailed;
  }
  write(slot.pixels);
  vulkan::util::FlushMappedMemoryRange(device_, slot.upload_memory, slot.upload_memory_type);
  slot.from_pixels = true;
  HandSlot(*image, times);
  return HandOver::kHanded;
}

void WindowPictures::HandSlot(int image, const Times& times) {
  Picture picture;
  picture.image = image;
  picture.frame_start_ns = times.frame_start_ns;
  picture.input_read_ns = times.input_read_ns;
  picture.handed_ns = PicturePainter::Now();
  picture.show_at_ns = times.show_at_ns;
  painter_->Hand(picture);
}

// The slot's image (or upload buffer) made for this size. The slot is free, so only the GPU may still use the old one.
bool WindowPictures::FitSlot(Slot& slot, const Size& size, bool for_pixels) {
  if (!SameSize(slot.size, size) && (slot.image || slot.upload)) {
    if (!WaitForQueue()) return false;
    DestroyImage(slot);
    DestroyUpload(slot);
  }
  slot.size = size;
  if (for_pixels) return slot.upload || CreateUpload(slot);
  return slot.image || CreateImage(slot);
}

bool WindowPictures::WaitForCopy(Slot& slot) {
  if (!slot.copy_pending) return true;
  const auto& dfn = device_->functions();
  if (dfn.vkWaitForFences(device_->device(), 1, &slot.copied, VK_TRUE, kGpuLostNs) != VK_SUCCESS) return false;
  slot.copy_pending = false;
  return true;
}

// Waits until the GPU has done everything submitted so far: a fence submitted alone signals after all of it.
bool WindowPictures::WaitForQueue() {
  const auto& dfn = device_->functions();
  if (dfn.vkResetFences(device_->device(), 1, &queue_reached_) != VK_SUCCESS) return false;
  {
    auto queue = device_->AcquireQueue(device_->queue_family_graphics_compute(), 0);
    if (dfn.vkQueueSubmit(queue.queue(), 0, nullptr, queue_reached_) != VK_SUCCESS) return false;
  }
  return dfn.vkWaitForFences(device_->device(), 1, &queue_reached_, VK_TRUE, kGpuLostNs) == VK_SUCCESS;
}

// --- the painting thread ------------------------------------------------------------------------------------------

void WindowPictures::Show(const Picture& picture) {
  // While a menu or an overlay is open the window's own thread paints, at its next turn, and always the newest
  // picture. So that none is replaced unseen, the last one is given the time between the two to be taken, but no more:
  // a window that takes none (minimized) must not hold up the line.
  if (last_publish_number_) {
    const std::chrono::nanoseconds until(last_published_ns_ + picture.handed_ns - last_shown_.handed_ns);
    presenter_->WaitForGuestOutputConsumed(
        last_publish_number_, std::chrono::steady_clock::time_point(
                                  std::chrono::duration_cast<std::chrono::steady_clock::duration>(until)));
  }
  Slot& slot = slots_[static_cast<size_t>(picture.image)];
  const uint64_t number = presenter_->GetGuestOutputPublishedCount() + 1;  // only this thread publishes
  if (observer_) {
    std::lock_guard<std::mutex> lock(published_mutex_);
    published_.push_back({number, picture});
  }
  // The presenter's own thread rules hold by themselves: with no deferred tail the whole refresh, the publishing and
  // (when it paints at once) the presenting end before the next picture's begin.
  const bool taken = presenter_->RefreshGuestOutput(
      slot.size.width, slot.size.height, slot.size.shape_x, slot.size.shape_y,
      [this, &slot](rex::ui::Presenter::GuestOutputRefreshContext& context) {
        context.SetIs8bpc(true);
        return CopyToPresenter(slot, static_cast<VulkanPresenter::VulkanGuestOutputRefreshContext&>(context));
      });
  if (!taken) refused_.fetch_add(1, std::memory_order_relaxed);
  last_shown_ = picture;
  last_published_ns_ = PicturePainter::Now();
  last_publish_number_ = presenter_->GetGuestOutputPublishedCount();
}

bool WindowPictures::CopyToPresenter(Slot& slot, VulkanPresenter::VulkanGuestOutputRefreshContext& target) {
  if (!WaitForCopy(slot)) return false;  // its command buffer; done long ago in practice
  const auto& dfn = device_->functions();
  VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
  if (dfn.vkBeginCommandBuffer(slot.commands, &begin) != VK_SUCCESS) return false;

  const VkImageMemoryBarrier to_copy = LayoutChange(target.image(), VK_IMAGE_LAYOUT_UNDEFINED,
                                                    VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
                                                    VK_ACCESS_TRANSFER_WRITE_BIT);
  const VkPipelineStageFlags last_use = target.image_ever_written_previously()
                                            ? VkPipelineStageFlags{VulkanPresenter::kGuestOutputInternalStageMask}
                                            : VkPipelineStageFlags{VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT};
  dfn.vkCmdPipelineBarrier(slot.commands, last_use, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1,
                           &to_copy);
  if (slot.from_pixels) {
    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = {slot.size.width, slot.size.height, 1};
    dfn.vkCmdCopyBufferToImage(slot.commands, slot.upload, target.image(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1,
                               &region);
  } else {
    VkImageCopy region{};
    region.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.dstSubresource = region.srcSubresource;
    region.extent = {slot.size.width, slot.size.height, 1};
    dfn.vkCmdCopyImage(slot.commands, slot.image, kReadyLayout, target.image(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                       1, &region);
  }
  const VkImageMemoryBarrier to_read =
      LayoutChange(target.image(), VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VulkanPresenter::kGuestOutputInternalLayout,
                   VK_ACCESS_TRANSFER_WRITE_BIT, VulkanPresenter::kGuestOutputInternalAccessMask);
  dfn.vkCmdPipelineBarrier(slot.commands, VK_PIPELINE_STAGE_TRANSFER_BIT,
                           VulkanPresenter::kGuestOutputInternalStageMask, 0, 0, nullptr, 0, nullptr, 1, &to_read);
  if (dfn.vkEndCommandBuffer(slot.commands) != VK_SUCCESS) return false;

  if (dfn.vkResetFences(device_->device(), 1, &slot.copied) != VK_SUCCESS) return false;
  VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
  submit.commandBufferCount = 1;
  submit.pCommandBuffers = &slot.commands;
  auto queue = device_->AcquireQueue(device_->queue_family_graphics_compute(), 0);
  slot.copy_pending = dfn.vkQueueSubmit(queue.queue(), 1, &submit, slot.copied) == VK_SUCCESS;
  return slot.copy_pending;
}

void WindowPictures::OnPainted(const rex::ui::Presenter::GuestOutputPaintRecord& record) {
  std::lock_guard<std::mutex> lock(observed_mutex_);
  if (observed_) observed_->Painted(record);
}

void WindowPictures::Painted(const rex::ui::Presenter::GuestOutputPaintRecord& record) {
  if (!record.presented) return;
  Shown shown;
  {
    std::lock_guard<std::mutex> lock(published_mutex_);
    const auto found = std::find_if(published_.begin(), published_.end(),
                                    [&](const Published& p) { return p.number == record.publish_number; });
    if (found == published_.end()) return;  // painted again
    shown.picture = found->picture;
    published_.erase(published_.begin(), found + 1);  // older ones were replaced before they were painted
  }
  shown.start_ns = record.start_ns;
  shown.end_ns = record.end_ns;
  shown.by_window_thread = record.ui_thread;
  observer_(shown);
}

// --- Vulkan objects -----------------------------------------------------------------------------------------------

bool WindowPictures::CreateSlots(int images) {
  const auto& dfn = device_->functions();
  VkFenceCreateInfo fence_info{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
  if (dfn.vkCreateFence(device_->device(), &fence_info, nullptr, &queue_reached_) != VK_SUCCESS) return false;
  VkCommandPoolCreateInfo pool_info{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
  pool_info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
  pool_info.queueFamilyIndex = device_->queue_family_graphics_compute();
  if (dfn.vkCreateCommandPool(device_->device(), &pool_info, nullptr, &pool_) != VK_SUCCESS) return false;
  slots_.resize(static_cast<size_t>(std::max(images, 1)));
  for (Slot& slot : slots_) {
    VkCommandBufferAllocateInfo info{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    info.commandPool = pool_;
    info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    info.commandBufferCount = 1;
    if (dfn.vkAllocateCommandBuffers(device_->device(), &info, &slot.commands) != VK_SUCCESS ||
        dfn.vkCreateFence(device_->device(), &fence_info, nullptr, &slot.copied) != VK_SUCCESS)
      return false;
  }
  return true;
}

bool WindowPictures::CreateImage(Slot& slot) {
  VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
  info.imageType = VK_IMAGE_TYPE_2D;
  info.format = kFormat;
  info.extent = {slot.size.width, slot.size.height, 1};
  info.mipLevels = 1;
  info.arrayLayers = 1;
  info.samples = VK_SAMPLE_COUNT_1_BIT;
  info.tiling = VK_IMAGE_TILING_OPTIMAL;
  info.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
  info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
  info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
  slot.image_used = false;
  if (!vulkan::util::CreateDedicatedAllocationImage(device_, info, vulkan::util::MemoryPurpose::kDeviceLocal,
                                                    slot.image, slot.image_memory))
    return false;
  VkImageViewCreateInfo view_info{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
  view_info.image = slot.image;
  view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
  view_info.format = kFormat;
  view_info.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
  if (device_->functions().vkCreateImageView(device_->device(), &view_info, nullptr, &slot.view) == VK_SUCCESS)
    return true;
  DestroyImage(slot);
  return false;
}

bool WindowPictures::CreateUpload(Slot& slot) {
  const VkDeviceSize bytes = VkDeviceSize{slot.size.width} * slot.size.height * sizeof(uint32_t);
  if (!vulkan::util::CreateDedicatedAllocationBuffer(device_, bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                                                     vulkan::util::MemoryPurpose::kUpload, slot.upload,
                                                     slot.upload_memory, &slot.upload_memory_type))
    return false;
  void* mapped = nullptr;
  if (device_->functions().vkMapMemory(device_->device(), slot.upload_memory, 0, VK_WHOLE_SIZE, 0, &mapped) ==
      VK_SUCCESS) {
    slot.pixels = static_cast<uint32_t*>(mapped);
    return true;
  }
  DestroyUpload(slot);
  return false;
}

// Destroying a null handle does nothing.
void WindowPictures::DestroyImage(Slot& slot) {
  const auto& dfn = device_->functions();
  dfn.vkDestroyImageView(device_->device(), slot.view, nullptr);
  dfn.vkDestroyImage(device_->device(), slot.image, nullptr);
  dfn.vkFreeMemory(device_->device(), slot.image_memory, nullptr);
  slot.view = VK_NULL_HANDLE;
  slot.image = VK_NULL_HANDLE;
  slot.image_memory = VK_NULL_HANDLE;
}

void WindowPictures::DestroyUpload(Slot& slot) {
  const auto& dfn = device_->functions();
  dfn.vkDestroyBuffer(device_->device(), slot.upload, nullptr);
  dfn.vkFreeMemory(device_->device(), slot.upload_memory, nullptr);  // unmaps it
  slot.upload = VK_NULL_HANDLE;
  slot.upload_memory = VK_NULL_HANDLE;
  slot.pixels = nullptr;
}

}  // namespace presenting
