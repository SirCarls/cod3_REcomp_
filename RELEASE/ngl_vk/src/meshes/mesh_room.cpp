#include "mesh_room.h"

#include <stdlib.h>
#include <string.h>

namespace {

bool MeshRoom::make(uint32_t units, uint32_t most_free)
{
    // (calloc, so that its pages are only taken as they are used)
    free_blocks_ = static_cast<FreeBlock *>(calloc((size_t)most_free + 1, sizeof *free_blocks_));
    if (!free_blocks_)
        return false;
    units_ = units;
    most_free_ = most_free;
    return true;
}

void MeshRoom::destroy()
{
    free(free_blocks_);
    *this = MeshRoom();
}

// List 0 is for 1 to 3 units; from 4 on there are four for each power of two.
uint32_t MeshRoom::list_for(uint32_t size)
{
    uint32_t power = 31;

    if (size < 4)
        return 0;
    while (!(size >> power))
        power--;
    return 1 + (power - 2) * 4 + (size >> (power - 2) & 3);
}

MeshRoom::Source MeshRoom::take(uint32_t size, Block *block)
{
    if (take_free_block(size, block))
        return Source::given_back;
    if (size > units_ - top_)
        return Source::none;
    block->first = top_;
    block->size = size;
    top_ += size;
    return Source::the_top;
}

bool MeshRoom::take_free_block(uint32_t size, Block *block)
{
    uint32_t list = list_for(size), best = 0, before_best = 0;

    // its own list: the smallest block that is large enough (one of exactly the size, when there is one)
    for (uint32_t before = 0, at = lists_[list]; at; before = at, at = free_blocks_[at].next) {
        const uint32_t units = free_blocks_[at].block.size;

        if (units < size || (best && units >= free_blocks_[best].block.size))
            continue;
        best = at;
        before_best = before;
        if (units == size)
            break;
    }
    if (!best) {    // a list of larger blocks: each of them is larger than anything the lists below it are for
        do
            list++;
        while (list < LISTS && !has_any(list));
        if (list == LISTS)
            return false;
        best = lists_[list];
    }

    FreeBlock &found = free_blocks_[best];

    if (before_best)
        free_blocks_[before_best].next = found.next;
    else
        lists_[list] = found.next;
    if (!lists_[list])
        lists_in_use_[list / 64] &= ~((uint64_t)1 << (list % 64));
    *block = found.block;
    free_units_ -= found.block.size;
    found.next = spare_places_;
    spare_places_ = best;
    return true;
}

bool MeshRoom::give_back(const Block &block)
{
    uint32_t place = spare_places_;

    if (!block.size)
        return true;
    if (place)
        spare_places_ = free_blocks_[place].next;
    else if (places_used_ < most_free_)
        place = ++places_used_;
    else
        return false;

    const uint32_t list = list_for(block.size);

    free_blocks_[place].block = block;
    free_blocks_[place].next = lists_[list];
    lists_[list] = place;
    lists_in_use_[list / 64] |= (uint64_t)1 << (list % 64);
    free_units_ += block.size;
    return true;
}

bool MeshRoom::put_back(const Block &block)
{
    if (block.first + block.size != top_)
        return give_back(block);
    top_ = block.first;
    return true;
}

// (The places of the free blocks are handed out one by one, so none of them has to be cleared.)
void MeshRoom::forget_all()
{
    top_ = 0;
    free_units_ = 0;
    memset(lists_, 0, sizeof lists_);
    memset(lists_in_use_, 0, sizeof lists_in_use_);
    places_used_ = spare_places_ = 0;
}

}  // namespace
