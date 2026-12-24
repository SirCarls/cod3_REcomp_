// A list whose room grows to the largest it has held and stays, so a frame that is no larger than an earlier one takes
// no memory. For plain values only (they are copied as bytes).
#pragma once

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

template <typename Item>
class GrowingList {
public:
    // Becomes a copy of these. false: no memory for them, and the list is empty.
    bool copy(const Item *items, uint32_t count)
    {
        count_ = 0;
        if (count > room_) {
            Item *const larger = static_cast<Item *>(realloc(items_, (size_t)count * sizeof(Item)));

            if (!larger)
                return false;
            items_ = larger;
            room_ = count;
        }
        if (count)
            memcpy(items_, items, (size_t)count * sizeof(Item));
        count_ = count;
        return true;
    }
    void clear() { count_ = 0; }
    void destroy()
    {
        free(items_);
        items_ = nullptr;
        count_ = room_ = 0;
    }

    uint32_t count() const { return count_; }
    const Item *items() const { return items_; }
    const Item &operator[](uint32_t at) const { return items_[at]; }

private:
    Item *items_ = nullptr;
    uint32_t count_ = 0, room_ = 0;
};

}  // namespace
