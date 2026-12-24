// Finished pictures on their way to the window: each waits in a Vulkan image of its own until its show time.
//
// The drawing thread draws (or copies) a finished picture into a free image and hands it over with its show time. The
// painting thread (PicturePainter) copies it into the presenter's image at that time and presents it. All submissions
// go to the presenter's one graphics queue, so "drawn, then copied, then drawn into again" holds by queue order plus
// the barriers here; fences are only waited for where the CPU touches memory or destroys an image.
//
// Knows the ReXGlue presenter and Vulkan, but no game.
#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>

#include <rex/ui/presenter.h>
#include <rex/ui/vulkan/presenter.h>

#include "game/picture_queue.h"

namespace presenting {

// Keeps finished pictures in Vulkan images of their own and puts each on the window at its show time.
class WindowPictures {
 public:
  struct Size {
    uint32_t width = 0, height = 0;
    uint32_t shape_x = 16, shape_y = 9;  // the picture's shape on the screen
  };
  // The picture's times, steady clock nanoseconds (Picture)
  struct Times {
    int64_t frame_start_ns = 0;
    int64_t input_read_ns = 0;
    int64_t show_at_ns = 0;
  };
  enum class HandOver {
    kHanded,
    kLeftOut,  // no free image: the picture is not shown
    kFailed,   // Vulkan refused; the caller may try another way
  };
  // When a picture was put on the screen: the paint's start and the present call's return (steady clock)
  struct Shown {
    Picture picture;
    int64_t start_ns = 0;
    int64_t end_ns = 0;
    bool by_window_thread = false;  // painted by the window's own thread (a menu or overlay is open)
  };

  // How a drawn image has to be left for the painting thread's copy, and its format
  static constexpr VkFormat kFormat = rex::ui::vulkan::VulkanPresenter::kGuestOutputFormat;
  static constexpr VkImageLayout kReadyLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
  static constexpr VkPipelineStageFlags kReadyStages = VK_PIPELINE_STAGE_TRANSFER_BIT;
  static constexpr VkAccessFlags kReadyAccess = VK_ACCESS_TRANSFER_READ_BIT;

  // Submits commands that draw the whole picture into image. after_stages: the stages of the image's last use, to wait
  // for (0: never used).
  using DrawPicture = std::function<bool(VkImage image, VkImageView view, VkPipelineStageFlags after_stages)>;
  // Writes width x height pixels of kFormat
  using WritePixels = std::function<void(uint32_t* pixels)>;
  // Told about every picture that reached the screen; on the thread that painted it, so it must be quick.
  using ShownObserver = std::function<void(const Shown&)>;

  // nullptr when Vulkan refuses. One at a time (the presenter has one paint observer).
  static std::unique_ptr<WindowPictures> Create(rex::ui::Presenter* presenter,
                                                const rex::ui::vulkan::VulkanDevice* device, int images,
                                                ShownObserver observer);
  ~WindowPictures();
  WindowPictures(const WindowPictures&) = delete;
  WindowPictures& operator=(const WindowPictures&) = delete;

  // The drawing thread. Neither waits for a picture to be shown.
  HandOver HandDrawn(const Size& size, const Times& times, const DrawPicture& draw);
  HandOver HandPixels(const Size& size, const Times& times, const WritePixels& write);

  // No picture is shown after it; those waiting are let go. Before the presenter goes.
  void Stop();

  PictureQueue::Counts GetCounts() const { return painter_->GetCounts(); }
  uint64_t RefusedByPresenter() const { return refused_.load(std::memory_order_relaxed); }

 private:
  struct Slot {
    Size size;
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory image_memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    bool image_used = false;
    // For pictures that come as pixels
    VkBuffer upload = VK_NULL_HANDLE;
    VkDeviceMemory upload_memory = VK_NULL_HANDLE;
    uint32_t upload_memory_type = UINT32_MAX;
    uint32_t* pixels = nullptr;
    bool from_pixels = false;  // the picture waiting is in upload, not in image
    // The copy into the presenter's image
    VkCommandBuffer commands = VK_NULL_HANDLE;
    VkFence copied = VK_NULL_HANDLE;
    bool copy_pending = false;
  };

  WindowPictures(rex::ui::Presenter* presenter, const rex::ui::vulkan::VulkanDevice* device, ShownObserver observer);
  bool CreateSlots(int images);
  bool CreateImage(Slot& slot);
  bool CreateUpload(Slot& slot);
  void DestroyImage(Slot& slot);
  void DestroyUpload(Slot& slot);
  bool FitSlot(Slot& slot, const Size& size, bool for_pixels);
  bool WaitForCopy(Slot& slot);
  bool WaitForQueue();

  void HandSlot(int image, const Times& times);
  void Show(const Picture& picture);
  bool CopyToPresenter(Slot& slot, rex::ui::vulkan::VulkanPresenter::VulkanGuestOutputRefreshContext& target);
  static void OnPainted(const rex::ui::Presenter::GuestOutputPaintRecord& record);
  void Painted(const rex::ui::Presenter::GuestOutputPaintRecord& record);

  rex::ui::Presenter* const presenter_;
  const rex::ui::vulkan::VulkanDevice* const device_;
  const ShownObserver observer_;
  std::vector<Slot> slots_;
  VkCommandPool pool_ = VK_NULL_HANDLE;  // the painting thread's
  VkFence queue_reached_ = VK_NULL_HANDLE;

  // The painting thread's: the last picture given to the presenter
  Picture last_shown_;
  uint64_t last_publish_number_ = 0;
  int64_t last_published_ns_ = 0;
  std::atomic<uint64_t> refused_{0};

  // Given to the presenter and not yet seen on the screen, by the presenter's number
  struct Published {
    uint64_t number = 0;
    Picture picture;
  };
  std::mutex published_mutex_;
  std::vector<Published> published_;
  static std::mutex observed_mutex_;
  static WindowPictures* observed_;  // whose pictures OnPainted is told about

  std::unique_ptr<PicturePainter> painter_;  // last: its thread uses all of the above
};

}  // namespace presenting
