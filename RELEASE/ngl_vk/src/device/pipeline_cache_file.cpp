// The pipeline cache kept in a file between runs (see pipeline_cache_file.h).
#include "pipeline_cache_file.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../ngl_vk_functions.h"
#include "monotonic_clock.h"

namespace {

int PipelineCacheFile::set_name(const char *name, const char *folder)
{
    if (!name) {
        memset(&settings_.name, 0, sizeof settings_.name);
        memset(&settings_.folder, 0, sizeof settings_.folder);
        return 0;
    }
    if (!nvpc_name_ok(name) || (folder && strlen(folder) >= sizeof settings_.folder)) {
        fprintf(stderr, "[ngl_vk] pipeline cache: the name \"%s\" or its folder can't be used (a name is 1 to 32 of "
                "A-Z a-z 0-9 . _ -): no file\n", name);
        return -1;
    }
    snprintf(settings_.name, sizeof settings_.name, "%s", name);
    snprintf(settings_.folder, sizeof settings_.folder, "%s", folder ? folder : "");
    return 0;
}

void PipelineCacheFile::set_feedback(bool device_takes_it)
{
    settings_.feedback = device_takes_it;
}

void PipelineCacheFile::start_finished(bool it_worked)
{
    this_start_.ready = it_worked;
}

void PipelineCacheFile::forget_this_start()
{
    this_start_ = ThisStart();
}

void PipelineCacheFile::begin(VkPhysicalDevice gpu, VkDevice device, bool device_is_borrowed)
{
    VkPipelineCacheCreateInfo info = { VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO };
    VkPhysicalDeviceProperties properties;
    const char *log = getenv("NGL_VK_PIPELINE_CACHE_LOG");
    const char *use_file = getenv("NGL_VK_PIPELINE_CACHE");
    char folder[NVPC_PATH_BYTES], why[160] = "";
    uint8_t *file = NULL;
    size_t file_length = 0, length = 0;
    const uint8_t *data = NULL;
    VkResult result;
    int read;

    this_start_ = ThisStart();
    this_start_.device = device;
    this_start_.log = log && log[0] >= '0' && log[0] <= '2' && !log[1] ? log[0] - '0' : 1;
    this_start_.feedback = device_is_borrowed && settings_.feedback;
    /* (core Vulkan 1.0, but looked for like any other: a loader without them only goes without the cache) */
    if (!vkCreatePipelineCache || !vkDestroyPipelineCache || !vkGetPipelineCacheData) {
        if (this_start_.log)
            fprintf(stderr, "[ngl_vk] pipeline cache: the device has no pipeline cache functions: none used\n");
        return;
    }
    vkGetPhysicalDeviceProperties(gpu, &properties);
    this_start_.key.vendor_id = properties.vendorID;
    this_start_.key.device_id = properties.deviceID;
    this_start_.key.driver_version = properties.driverVersion;
    memcpy(this_start_.key.uuid, properties.pipelineCacheUUID, NVPC_UUID_BYTES);
    if (!settings_.name[0])
        snprintf(this_start_.loaded, sizeof this_start_.loaded, "no file (the program names none)");
    else if (use_file && use_file[0] == '0')
        snprintf(this_start_.loaded, sizeof this_start_.loaded, "the file left alone (NGL_VK_PIPELINE_CACHE=0)");
    else if (!settings_.folder[0] && nvpc_default_folder(settings_.name, folder, sizeof folder) != 0)
        snprintf(this_start_.loaded, sizeof this_start_.loaded,
                 "no file (no per-user cache folder: no HOME / LOCALAPPDATA)");
    else if (settings_.folder[0] &&
             (size_t)snprintf(folder, sizeof folder, "%s", settings_.folder) >= sizeof folder)
        snprintf(this_start_.loaded, sizeof this_start_.loaded, "no file (its folder's name is too long)");
    else if (nvpc_file_path(folder, settings_.name, this_start_.path, sizeof this_start_.path))
        snprintf(this_start_.loaded, sizeof this_start_.loaded, "no file (its path is too long)");
    else {
        this_start_.disk = 1;
        /* (a folder that can't be made or written: said once here, then the file is only read, as a read-only
         * install's; no save tries and fails at every level and shutdown) */
        this_start_.writable = nvpc_folder_writable(folder) == 0;
        if (!this_start_.writable && this_start_.log)
            fprintf(stderr, "[ngl_vk] pipeline cache: its folder %s can't be made or written: the cache is kept in "
                    "memory only (the file, if there, is still read)\n", folder);
        read = nvpc_read_file(this_start_.path, &file, &file_length, why, sizeof why);
        if (read == 0)
            snprintf(this_start_.loaded, sizeof this_start_.loaded, "none yet (made at the first save)");
        else if (read < 0 || nvpc_check(file, file_length, &this_start_.key, &data, &length, why, sizeof why))
            snprintf(this_start_.loaded, sizeof this_start_.loaded, "left unused, started empty: %s", why);
        else {
            info.initialDataSize = length;
            info.pInitialData = data;
        }
    }
    result = vkCreatePipelineCache(this_start_.device, &info, NULL, &this_start_.cache);
    if (result != VK_SUCCESS && info.initialDataSize) {
        /* (a driver is meant to take or quietly drop any data; one that refuses it gets an empty cache) */
        snprintf(this_start_.loaded, sizeof this_start_.loaded,
                 "left unused, started empty: the driver refused it (%d)", (int)result);
        info.initialDataSize = 0;
        info.pInitialData = NULL;
        result = vkCreatePipelineCache(this_start_.device, &info, NULL, &this_start_.cache);
    }
    if (result == VK_SUCCESS && info.initialDataSize) {
        this_start_.loaded_bytes = length;
        this_start_.file.bytes = length;
        /* (the header's checksum, just checked against the data) */
        this_start_.file.checksum = nvpc_get64(file + 56);
        this_start_.file.known = 1;
        snprintf(this_start_.loaded, sizeof this_start_.loaded, "loaded %zu bytes", length);
    }
    free(file);
    if (result != VK_SUCCESS) {
        this_start_.cache = VK_NULL_HANDLE;
        this_start_.disk = 0;
        snprintf(this_start_.loaded, sizeof this_start_.loaded, "none: vkCreatePipelineCache failed (%d)", (int)result);
    }
    if (this_start_.log)
        fprintf(stderr, "[ngl_vk] pipeline cache: %s: %s%s%s\n",
                this_start_.disk ? this_start_.path : "in memory only", this_start_.loaded,
                this_start_.disk && !this_start_.writable ? " (read only: never written this start)" : "",
                this_start_.feedback ? " (hits and misses from creation feedback)" : "");
}

VkResult PipelineCacheFile::make_pipelines(uint32_t count, const VkGraphicsPipelineCreateInfo *infos,
                                           const VkAllocationCallbacks *allocator, VkPipeline *pipelines)
{
    VkGraphicsPipelineCreateInfo fed_info;
    VkPipelineCreationFeedbackCreateInfoEXT feedback_info = {
        VK_STRUCTURE_TYPE_PIPELINE_CREATION_FEEDBACK_CREATE_INFO_EXT };
    VkPipelineCreationFeedbackEXT feedback, stage_feedback[MOST_STAGES];
    const int fed = this_start_.feedback && count == 1 && infos[0].stageCount <= MOST_STAGES;
    uint64_t began, took;
    VkResult result;

    memset(&feedback, 0, sizeof feedback);
    if (fed) {
        fed_info = infos[0];
        feedback_info.pNext = fed_info.pNext;
        feedback_info.pPipelineCreationFeedback = &feedback;
        feedback_info.pipelineStageCreationFeedbackCount = fed_info.stageCount;
        feedback_info.pPipelineStageCreationFeedbacks = stage_feedback;
        fed_info.pNext = &feedback_info;
        infos = &fed_info;
    }
    began = monotonic_clock_ns();
    result = vkCreateGraphicsPipelines(this_start_.device, this_start_.cache, count, infos, allocator, pipelines);
    took = monotonic_clock_ns() - began;
    this_start_.create_ns += took;
    this_start_.pipelines += count;
    if (result == VK_SUCCESS)
        this_start_.made_since_save += count;
    if (fed && (feedback.flags & VK_PIPELINE_CREATION_FEEDBACK_VALID_BIT_EXT)) {
        if (feedback.flags & VK_PIPELINE_CREATION_FEEDBACK_APPLICATION_PIPELINE_CACHE_HIT_BIT_EXT)
            this_start_.hits++;
        else
            this_start_.misses++;
    }
    if (this_start_.log >= 2)
        fprintf(stderr, "[ngl_vk] pipeline cache: pipeline %u made in %.2f ms%s\n", this_start_.pipelines,
                (double)took / 1e6,
                !fed || !(feedback.flags & VK_PIPELINE_CREATION_FEEDBACK_VALID_BIT_EXT) ? ""
                : feedback.flags & VK_PIPELINE_CREATION_FEEDBACK_APPLICATION_PIPELINE_CACHE_HIT_BIT_EXT ? ", a hit"
                : ", a miss");
    return result;
}

void PipelineCacheFile::summary(const char *when)
{
    char counts[64] = "no creation feedback";

    if (!this_start_.log)
        return;
    if (this_start_.feedback)
        snprintf(counts, sizeof counts, "hits %u, misses %u", this_start_.hits, this_start_.misses);
    fprintf(stderr, "[ngl_vk] pipeline cache (%s, %s): %u pipelines made in %.1f ms (%s); at the start %s; saved %llu "
            "bytes; save failures %u\n", settings_.name[0] ? settings_.name : "unnamed", when,
            this_start_.pipelines, (double)this_start_.create_ns / 1e6, counts, this_start_.loaded,
            (unsigned long long)this_start_.saved_bytes, this_start_.save_failures);
}

int PipelineCacheFile::save()
{
    size_t size = 0;
    uint8_t *data = NULL;
    char why[160];
    uint64_t checksum;
    VkResult result = VK_INCOMPLETE;

    if (!this_start_.cache || !this_start_.disk || !this_start_.writable || !this_start_.made_since_save)
        return 1;
    /* the size, then the data; again if it grew between the two (VK_INCOMPLETE) */
    for (int attempt = 0; attempt < 3 && result == VK_INCOMPLETE; attempt++) {
        free(data);
        data = NULL;
        result = vkGetPipelineCacheData(this_start_.device, this_start_.cache, &size, NULL);
        if (result != VK_SUCCESS)
            break;
        if (size > NVPC_MAX_DATA_BYTES) {
            fprintf(stderr, "[ngl_vk] pipeline cache: %zu bytes, more than the %u kept: not saved\n", size,
                    NVPC_MAX_DATA_BYTES);
            this_start_.made_since_save = 0;     /* (said once; tried again only after more pipelines) */
            this_start_.save_failures++;
            return -1;
        }
        data = (uint8_t *)malloc(size ? size : 1u);
        if (!data) {
            result = VK_ERROR_OUT_OF_HOST_MEMORY;
            break;
        }
        result = vkGetPipelineCacheData(this_start_.device, this_start_.cache, &size, data);
    }
    if (result != VK_SUCCESS) {
        fprintf(stderr, "[ngl_vk] pipeline cache: its data couldn't be read (%d): not saved\n", (int)result);
        free(data);
        this_start_.save_failures++;
        return -1;
    }
    if (nvpc_same_as_file(&this_start_.file, data, size, &checksum)) {
        free(data);
        this_start_.made_since_save = 0;     /* (the file already holds exactly this data) */
        return 1;
    }
    if (nvpc_write_file(this_start_.path, &this_start_.key, data, size, why, sizeof why)) {
        fprintf(stderr, "[ngl_vk] pipeline cache: %s not saved: %s (no more saves this start: the cache stays in "
                "memory)\n", this_start_.path, why);
        free(data);
        this_start_.save_failures++;
        this_start_.writable = 0;
        return -1;
    }
    free(data);
    this_start_.saved_bytes = size;
    this_start_.file.bytes = size;
    this_start_.file.checksum = checksum;
    this_start_.file.known = 1;
    this_start_.made_since_save = 0;
    return 0;
}

void PipelineCacheFile::end()
{
    if (this_start_.cache) {
        if (this_start_.ready)
            save();
        summary("at shutdown");
        vkDestroyPipelineCache(this_start_.device, this_start_.cache, NULL);
    }
    this_start_ = ThisStart();
}

}  // namespace
