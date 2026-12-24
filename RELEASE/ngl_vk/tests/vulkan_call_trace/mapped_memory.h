// The memory a program writes and the GPU reads: every mapped range, so that its contents can be part of the trace at
// the moment a batch is handed to the GPU. Memory the GPU writes (a buffer that is a copy's destination or a storage
// buffer is bound to it) is only named: what is in it depends on how far the GPU is.
#pragma once

#include <map>

#include <vulkan/vulkan.h>

#include "call_trace.h"

class MappedMemory {
public:
    void allocated(VkDeviceMemory memory, VkDeviceSize size) { ranges_[memory].size = size; }
    void mapped(VkDeviceMemory memory, VkDeviceSize offset, VkDeviceSize size, const void *start)
    {
        Range &range = ranges_[memory];

        range.start = start;
        range.mapped_size = size == VK_WHOLE_SIZE ? range.size - offset : size;
    }
    // What the program leaves in the range is written down now, since it cannot be read later.
    void unmapped(VkDeviceMemory memory, CallTrace &trace)
    {
        write_range(memory, ranges_[memory], trace);
        ranges_[memory].start = nullptr;
    }
    void freed(VkDeviceMemory memory) { ranges_.erase(memory); }

    void buffer_made(VkBuffer buffer, VkBufferUsageFlags usage) { usage_of_[buffer] = usage; }
    void buffer_bound(VkBuffer buffer, VkDeviceMemory memory)
    {
        if (usage_of_[buffer] & (VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT))
            ranges_[memory].gpu_writes_it = true;
    }

    // One line per mapped range, in the order the memory was allocated.
    void write_contents(CallTrace &trace) const
    {
        std::map<unsigned long, std::pair<VkDeviceMemory, const Range *>> in_order;

        for (const auto &[memory, range] : ranges_)
            if (range.start)
                in_order[trace.number_of("VkDeviceMemory", (uint64_t)memory)] = { memory, &range };
        for (const auto &[number, entry] : in_order)
            write_range(entry.first, *entry.second, trace);
    }

private:
    struct Range {
        VkDeviceSize size = 0, mapped_size = 0;
        const void *start = nullptr;    // while it is mapped
        bool gpu_writes_it = false;
    };

    static void write_range(VkDeviceMemory memory, const Range &range, CallTrace &trace)
    {
        const unsigned long number = trace.number_of("VkDeviceMemory", (uint64_t)memory);
        char line[160];

        if (range.gpu_writes_it)
            snprintf(line, sizeof line, "  mapped VkDeviceMemory %lu: %llu bytes, the GPU writes them", number,
                     (unsigned long long)range.mapped_size);
        else
            snprintf(line, sizeof line, "  mapped VkDeviceMemory %lu: %llu bytes, hash %016" PRIx64, number,
                     (unsigned long long)range.mapped_size, hash_of_bytes(range.start, (size_t)range.mapped_size));
        trace.remark(line);
    }

    std::map<VkDeviceMemory, Range> ranges_;
    std::map<VkBuffer, VkBufferUsageFlags> usage_of_;
};
