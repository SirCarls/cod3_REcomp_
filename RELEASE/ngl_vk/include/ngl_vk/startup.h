/* Part of ngl_vk.h: starting the renderer, on a device of its own or on the host's, and the pipeline cache file. Include ngl_vk.h, not this file (lines 15-68 of the one-file header). */
/* Starts Vulkan on the best GPU it finds, with a target of width x height. Returns 0 when it is ready. */
int ngl_vk_init(uint32_t width, uint32_t height);

/* [rexglue-native] 2026-11-09: ngl_vk doesn't link the Vulkan loader; it opens the system's when it starts
 * (libvulkan.so.1 on Linux, vulkan-1.dll on Windows). This opens it if it isn't open yet and returns its file name, or
 * NULL when there is none (ngl_vk_init and ngl_vk_init_on_device then fail; the reason is on stderr). */
const char *ngl_vk_loader(void);

/* Instead of ngl_vk_init: draws on a Vulkan device someone else made (Call of Duty 3's, the SDK presenter's), so the
 * target can reach their window on the GPU (ngl_vk_output) rather than through the host. instance, gpu and device are
 * the VkInstance, VkPhysicalDevice and VkDevice, made through the system's Vulkan loader, the one ngl_vk opens
 * ([rexglue-native] 2026-11-09: ngl_vk finds their functions through it); ngl_vk submits to
 * queue queue_index of queue_family. That queue is shared, so ngl_vk holds it around each use: lock(user) before,
 * which returns the VkQueue, and unlock(user) after, on the same thread. No window (ngl_vk_set_window is not used),
 * and ngl_vk_shutdown leaves the device and the instance to their owner. Returns 0 when it is ready. */
typedef void *(*ngl_vk_queue_lock)(void *user);
typedef void (*ngl_vk_queue_unlock)(void *user);
int ngl_vk_init_on_device(uint32_t width, uint32_t height, void *instance, void *gpu, void *device,
                          uint32_t queue_family, uint32_t queue_index, ngl_vk_queue_lock lock,
                          ngl_vk_queue_unlock unlock, void *user);

/* Whether each draw also copies the target out for the host (ngl_vk_target_pixels): 1, the default, or 0, when the
 * target only goes on through ngl_vk_output. */
void ngl_vk_set_readback(int on);

/* [rexglue-native thread2] 2026-12-07 vkcache: the pipeline cache's file. ngl_vk makes every pipeline through one
 * VkPipelineCache; with a name the cache is also kept in a file between runs, so the driver reuses what it compiled
 * before (a warm start skips most of the shader compiles that made slow starts). Before ngl_vk_init /
 * ngl_vk_init_on_device (a setting: kept across ngl_vk_shutdown; given later it applies from the next start).
 *   name: the program's, one file each ("cod3", "cod3mp", "bro", "fh"): 1 to 32 of A-Z a-z 0-9 . _ -. NULL: no file
 *     (the default): the cache lives in memory for the run only, and nothing is read or written.
 *   folder: where the file goes (UTF-8, made if missing), e.g. the program's own cache folder. NULL: the per-user
 *     cache folder: Linux $XDG_CACHE_HOME/<name>/ngl_vk (or ~/.cache/<name>/ngl_vk), Windows
 *     %LOCALAPPDATA%\<name>\ngl_vk. The file is <folder>/<name>.pcache.
 * The file is checked at the start against this GPU and driver (vendor, device, driver version, pipelineCacheUUID;
 * Vulkan's own header; length; checksum): anything wrong and it is left unused, with one line on stderr. It is written
 * at ngl_vk_shutdown and by ngl_vk_save_pipeline_cache, through a temporary file and a rename, never above 64 MB.
 * Environment: NGL_VK_PIPELINE_CACHE=0 leaves the file alone for a run; NGL_VK_PIPELINE_CACHE_LOG=0 no lines, 1 (the
 * default) a line at the start and a summary at each save, 2 also a line per pipeline. 0, or -1 for a name or folder
 * that can't be used (then no file). */
#define NGL_VK_PIPELINE_CACHE 1
int ngl_vk_set_pipeline_cache_name(const char *name, const char *folder);

/* With ngl_vk_init_on_device: the owner's device takes VkPipelineCreationFeedbackCreateInfo (Vulkan 1.3, or
 * VK_EXT_pipeline_creation_feedback turned on), so the summaries count cache hits and misses. 0, the default: no
 * feedback asked for (ngl_vk's own device never has it). A setting, before the start. */
void ngl_vk_set_pipeline_cache_feedback(int device_has_it);

/* Writes the cache's file now, if pipelines were made since the last save (e.g. once a level has loaded and drawn:
 * a program that never calls ngl_vk_shutdown, as CoD3, saves only this way), with a summary line. On the thread that
 * uses ngl_vk. 0 (saved, or nothing new to save), -1 before the start or when it couldn't be written (said on
 * stderr). */
int ngl_vk_save_pipeline_cache(void);

