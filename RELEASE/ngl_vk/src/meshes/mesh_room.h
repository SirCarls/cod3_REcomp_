// One kind of room that all meshes share (their corners' buffer, or their indices'), as a line of units from 0 up.
//
// [native1201] 2026-12-01 H2c. A mesh takes one block of it and gives the block back whole. While nothing is given
// back, every block comes from the top: right after the last one, so a game that never gives a mesh back has its
// meshes one after the other.
//
// A block given back goes on a list for its size, one of four lists for each power of two. Blocks are never split or
// merged. A new mesh gets the smallest block of its own list that is large enough, else one from the list of the next
// larger size that has any, and only then one from the top. So a level that streams the same meshes out and in again
// finds a block of exactly the size each time, and the top stays where it is. It only rises for what no free block can
// take: it is never higher than the most units that live and waiting meshes had at once, plus the free blocks of other
// sizes.
//
// This class only keeps the books, and knows nothing of the GPU.
#pragma once

#include <stdint.h>

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class MeshRoom {
public:
    struct Block {
        uint32_t first = 0, size = 0;   // in units
    };
    // Where a block came from.
    enum class Source { none, the_top, given_back };

    // units: how much room there is. most_free: how many free blocks it can keep in mind. false: no memory for that.
    bool make(uint32_t units, uint32_t most_free);
    void destroy();

    // Everything below the top is taken, or is a free block.
    uint32_t top() const { return top_; }
    uint64_t free_units() const { return free_units_; }

    // A block of at least this many units (1 or more).
    Source take(uint32_t size, Block *block);
    // One that take() just gave and that is not needed after all: the top falls back to where it was, or the block is
    // free again. This and give_back() are false when there are too many free blocks to keep this one in mind: its
    // units are lost until forget_all().
    bool put_back(const Block &block);
    bool give_back(const Block &block);

    // All of it free again.
    void forget_all();

private:
    static constexpr uint32_t LISTS = 128;      // (1 + 4 x 30 + 3 are used)

    struct FreeBlock {
        Block block;
        uint32_t next;      // on its list: a place in free_blocks_, 0 at the end
    };

    static uint32_t list_for(uint32_t size);
    bool take_free_block(uint32_t size, Block *block);
    bool has_any(uint32_t list) const { return (lists_in_use_[list / 64] >> (list % 64) & 1) != 0; }

    uint32_t units_ = 0;
    uint32_t top_ = 0;
    uint64_t free_units_ = 0;
    uint32_t lists_[LISTS] = {};            // each list's first block, 0: empty
    uint64_t lists_in_use_[LISTS / 64] = {};    // a bit for each list that isn't empty
    FreeBlock *free_blocks_ = nullptr;      // places 1 to most_free_
    uint32_t most_free_ = 0;
    uint32_t places_used_ = 0;              // the places used so far; of these,
    uint32_t spare_places_ = 0;             // the ones that are empty again, chained as a list is
};

}  // namespace
