// The pipeline cache kept in a file between runs.
//
// [rexglue-native thread2] 2026-12-07 vkcache: one VkPipelineCache for every pipeline ngl_vk makes, on its own device
// and on a borrowed one alike, kept in a file between runs (ngl_vk_pcache.h: the file, its checks, the atomic write).
// Until then every pipeline was made with no cache, so each start compiled every shader variant again, and that is
// the slow part of a start under load (BRO: 3.9 s in the mesh pipelines in one Wine start; CoD3 and cod3mp: 27 of
// 264 logged starts over 10 s, helpers/vkstart/STARTS.md).
//   - The file is used only when the program names it (ngl_vk_set_pipeline_cache_name) before the start. Without a
//     name the cache lives in memory for the run (pipelines made twice in one run, MSAA twins after a target change,
//     come from it) and nothing is read or written: such a program starts as it did.
//   - begin(), after the device is there and before the first pipeline, reads the file; anything wrong with it
//     (another GPU or driver, cut short, damaged) leaves it unused with one line saying why, and the start goes on
//     empty.
//   - Saved at ngl_vk_shutdown (when the start had finished) and whenever the program asks
//     (ngl_vk_save_pipeline_cache, e.g. after a level has loaded), only when pipelines were made since the last save.
//   - Lines on stderr (NGL_VK_PIPELINE_CACHE_LOG): 1, the default, one line at the start (the file and what became
//     of it) and one summary at each save and at shutdown; 2, also one line per pipeline (its time, hit or miss);
//     0, none. NGL_VK_PIPELINE_CACHE=0 leaves the file alone for a run (cold-start comparisons): in memory only.
//   - Hits and misses come from VK_EXT_pipeline_creation_feedback (core in Vulkan 1.3), asked for only when the
//     owner of a borrowed device says its device takes it (ngl_vk_set_pipeline_cache_feedback); ngl_vk's own device
//     is a Vulkan 1.0 one without that extension, so there the lines have the bytes loaded and saved and the time
//     instead.
// Threads: every function here runs on the thread that uses ngl_vk (Vulkan makes pipelines through one cache from
// any thread and reads its data at any time, but these counters and the file are ngl_vk's own, unlocked, as the
// rest of ngl_vk is).
#pragma once

#include <stdint.h>

#include "../ngl_vk_pcache.h"
#include "../vulkan_types.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class PipelineCacheFile {
public:
    // The settings, kept across ngl_vk_shutdown.
    // The file's name and folder (ngl_vk_set_pipeline_cache_name): name NULL, no file; folder NULL or "", the
    // per-user cache folder. 0, or -1 for a name or folder that can't be used (said on stderr; nothing changes).
    int set_name(const char *name, const char *folder);
    // The borrowed device takes VkPipelineCreationFeedbackCreateInfo (ngl_vk_set_pipeline_cache_feedback).
    void set_feedback(bool device_takes_it);

    // After the device and its functions are there, before the first pipeline: the cache, from the file when there
    // is a good one. Never fails the start: at worst there is no cache and pipelines are made as before.
    void begin(VkPhysicalDevice gpu, VkDevice device, bool device_is_borrowed);

    // Every graphics pipeline ngl_vk makes is made here: vkCreateGraphicsPipelines on ngl_vk's device, through the
    // cache, timed (the same arguments as there, less the device and the cache). With feedback, each pipeline's
    // info is copied with a VkPipelineCreationFeedbackCreateInfo put in front of its own pNext chain (one per stage
    // too: before Vulkan 1.3 the stage count had to match); the caller's info is never changed.
    VkResult make_pipelines(uint32_t count, const VkGraphicsPipelineCreateInfo *infos,
                            const VkAllocationCallbacks *allocator, VkPipeline *pipelines);

    // The start finished: when it worked, ngl_vk_shutdown saves (a failed start never overwrites the file).
    void start_finished(bool it_worked);

    // The cache's data into the file, when pipelines were made since the start or the last save. One guard more:
    // data whose size and checksum both equal the file's is not written again (a start whose pipelines all came
    // from the file, FH's restart at a resize for one, when the driver gives back the same bytes). The size alone
    // never skips a save: other contents can have the same size. 0 saved, 1 nothing to save (or no file to write
    // this start), -1 not saved (said on stderr once: no more saves are tried this start; the file before stays
    // as it was).
    int save();

    // One summary line on stderr (when: "at shutdown", "saved when asked", ...).
    void summary(const char *when);

    // At ngl_vk_shutdown, while the device is still there: the last save (a finished start only), the summary, the
    // cache gone.
    void end();

    // At the end of ngl_vk_shutdown, with or without a device: nothing of this start is kept. The settings stay.
    void forget_this_start();

private:
    static constexpr uint32_t MOST_STAGES = 8u;    // of one pipeline made with creation feedback

    struct Settings {
        char name[NVPC_NAME_BYTES];         // "": no file
        char folder[NVPC_PATH_BYTES];       // "": the per-user cache folder (nvpc_default_folder)
        int feedback;                       // the borrowed device takes VkPipelineCreationFeedbackCreateInfo
    };

    struct ThisStart {                      // cleared at ngl_vk_shutdown
        VkDevice device;                    // the device the pipelines are made on, from begin()
        VkPipelineCache cache;              // VK_NULL_HANDLE: pipelines are made without one (as before)
        int log;                            // NGL_VK_PIPELINE_CACHE_LOG: 0, 1 or 2
        int disk;                           // the file is read this start (path holds it)
        int writable;                       // and written: its folder could be made and written (BRO review
                                            // 2026-12-07: a folder that can't be is said once, and the cache
                                            // stays in memory)
        int feedback;                       // each pipeline is made with creation feedback
        int ready;                          // the start finished: ngl_vk_shutdown saves
        char path[NVPC_PATH_BYTES];
        char loaded[192];                   // what became of the file at the start, for the summaries
        struct nvpc_key key;
        uint64_t loaded_bytes, saved_bytes; // the driver's data given at the start, and in the last save
        struct nvpc_known file;             // the file's data, loaded or saved: a save of exactly that data (same
                                            // size and checksum; the size alone is not enough) is skipped
        uint64_t create_ns;                 // time inside vkCreateGraphicsPipelines, every pipeline of this start
        uint32_t pipelines, hits, misses;   // pipelines made; of them, found in the cache or not (feedback only)
        uint32_t made_since_save;           // pipelines made since the start or the last save: 0, nothing to save
        uint32_t save_failures;
    };

    Settings settings_ = {};
    ThisStart this_start_ = {};
};

}  // namespace
