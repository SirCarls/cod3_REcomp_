// Which mesh numbers are in use, and where each mesh is in the corners' and the indices' buffer.
//
// [native1201] 2026-12-01 H2c. A game that only makes meshes gets 1, 2, 3 and so on, each mesh right after the last
// one. It can also give a mesh back (ngl_vk_mesh_free). The number and its room then wait until no frame that may draw
// the mesh can still be on the GPU: given back in frame t, it is free from frame t + 2 on, when frame t + 1 is done
// too (FrameCommands::frame_being_built() counts them; the textures do the same, TextureNumbers).
//
// This class only keeps the books. What a mesh is made of goes into the buffers through GeometryBuffers.
#pragma once

#include <stdint.h>

#include "mesh_room.h"
#include "ngl_vk.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class MeshNumbers {
public:
    static constexpr uint32_t MOST = 65536;     // meshes at a time

    // Where a mesh's triangles are.
    struct Place {
        uint32_t first_corner, first_index;
        uint32_t index_count;       // 0 once it is given back, so that a draw that still names it draws nothing
    };

    constexpr MeshNumbers(uint32_t corner_room, uint32_t index_room)
        : corner_room_(corner_room), index_room_(index_room) {}

    // The books are made with the first mesh (6 MB, of which only the pages that are written are ever taken). false:
    // no memory for them.
    bool make();
    bool are_made() const { return books_ != nullptr; }
    // At ngl_vk_shutdown: the next start begins with number 1 and all the room again, and counts from 0.
    void destroy();

    // The numbers from 1 to this one have been given out since the start (or since forget_all()).
    uint32_t highest() const { return highest_; }
    const Place &place(uint32_t number) const { return books_->meshes[number].place; }
    // The corners that are taken, or were given back below ones that are.
    uint32_t corners_used() const { return corners_.top(); }

    // A new mesh's number, with room for it; 0 when there is none.
    uint32_t take(uint32_t corner_count, uint32_t index_count);
    // The mesh just made is not to be, before anything drew it: what it had is free again at once.
    void undo(uint32_t number);

    // Nothing (but counted) for a number that has no mesh.
    void give_back(uint32_t number, uint64_t frame);
    // At the start of this frame: what was given back two frames ago or earlier is free now.
    void free_waiting(uint64_t frame);

    // Every number and all room free again. (The counts go on.)
    void forget_all();

    void report(ngl_vk_mesh_counts *counts) const;

private:
    // The most free blocks of one kind of room: one for each number that waits or is free, and one for each block a
    // smaller mesh has taken over.
    static constexpr uint32_t MOST_FREE_BLOCKS = 2 * MOST;

    enum class State : uint8_t { live, waiting, free };
    struct Mesh {
        Place place;
        uint32_t corner_block, index_block;     // the sizes of its blocks: what it asked for, or more
        State state;
        uint64_t given_back_in;                 // the frame, while it waits
    };
    struct Books {
        Mesh meshes[MOST + 1];
        uint32_t waiting_numbers[MOST];         // oldest first
        uint32_t free_numbers[MOST];            // the last one is given out first
    };

    uint32_t corner_room_, index_room_;
    Books *books_ = nullptr;
    MeshRoom corners_, indices_;
    uint32_t highest_ = 0, waiting_count_ = 0, free_count_ = 0;
    // since the start:
    uint64_t made_ = 0, given_back_ = 0, ignored_ = 0;      // ignored: given back without having a mesh
    uint64_t reused_numbers_ = 0, reused_blocks_ = 0, lost_blocks_ = 0;
    uint64_t refused_ = 0;                                  // no number or no room for them
};

}  // namespace
