#include "mesh_numbers.h"

#include <stdlib.h>
#include <string.h>

namespace {

bool MeshNumbers::make()
{
    books_ = static_cast<Books *>(calloc(1, sizeof *books_));
    if (books_ && corners_.make(corner_room_, MOST_FREE_BLOCKS) && indices_.make(index_room_, MOST_FREE_BLOCKS))
        return true;
    destroy();
    return false;
}

void MeshNumbers::destroy()
{
    free(books_);
    corners_.destroy();
    indices_.destroy();
    *this = MeshNumbers(corner_room_, index_room_);
}

uint32_t MeshNumbers::take(uint32_t corner_count, uint32_t index_count)
{
    MeshRoom::Block corners, indices;

    if (!corner_count || !index_count || (!free_count_ && highest_ == MOST)) {
        refused_++;
        return 0;
    }
    const MeshRoom::Source corners_from = corners_.take(corner_count, &corners);
    if (corners_from == MeshRoom::Source::none) {
        refused_++;
        return 0;
    }
    const MeshRoom::Source indices_from = indices_.take(index_count, &indices);
    if (indices_from == MeshRoom::Source::none) {
        lost_blocks_ += !corners_.put_back(corners);
        refused_++;
        return 0;
    }
    reused_blocks_ += (corners_from == MeshRoom::Source::given_back) + (indices_from == MeshRoom::Source::given_back);
    reused_numbers_ += free_count_ != 0;
    made_++;

    const uint32_t number = free_count_ ? books_->free_numbers[--free_count_] : ++highest_;
    Mesh &mesh = books_->meshes[number];

    mesh.place = { corners.first, indices.first, index_count };
    mesh.corner_block = corners.size;
    mesh.index_block = indices.size;
    mesh.state = State::live;
    return number;
}

void MeshNumbers::undo(uint32_t number)
{
    Mesh &mesh = books_->meshes[number];

    lost_blocks_ += !indices_.put_back({ mesh.place.first_index, mesh.index_block });
    lost_blocks_ += !corners_.put_back({ mesh.place.first_corner, mesh.corner_block });
    mesh.place.index_count = 0;
    made_--;
    if (number == highest_) {
        highest_--;
    } else {
        mesh.state = State::free;
        books_->free_numbers[free_count_++] = number;
    }
}

void MeshNumbers::give_back(uint32_t number, uint64_t frame)
{
    if (!books_)        // no mesh was ever made, and nothing is counted yet
        return;
    if (!number || number > highest_ || books_->meshes[number].state != State::live) {
        ignored_++;
        return;
    }
    Mesh &mesh = books_->meshes[number];

    mesh.place.index_count = 0;
    mesh.state = State::waiting;
    mesh.given_back_in = frame;
    books_->waiting_numbers[waiting_count_++] = number;
    given_back_++;
}

void MeshNumbers::free_waiting(uint64_t frame)
{
    uint32_t still_waiting = 0;

    for (uint32_t i = 0; i < waiting_count_; i++) {
        const uint32_t number = books_->waiting_numbers[i];
        Mesh &mesh = books_->meshes[number];

        if (mesh.given_back_in + 2 > frame) {
            books_->waiting_numbers[still_waiting++] = number;
            continue;
        }
        lost_blocks_ += !corners_.give_back({ mesh.place.first_corner, mesh.corner_block });
        lost_blocks_ += !indices_.give_back({ mesh.place.first_index, mesh.index_block });
        mesh.state = State::free;
        books_->free_numbers[free_count_++] = number;
    }
    waiting_count_ = still_waiting;
}

void MeshNumbers::forget_all()
{
    highest_ = waiting_count_ = free_count_ = 0;
    corners_.forget_all();
    indices_.forget_all();
}

void MeshNumbers::report(ngl_vk_mesh_counts *counts) const
{
    memset(counts, 0, sizeof *counts);
    counts->corner_room = corner_room_;
    counts->index_room = index_room_;
    if (!books_)
        return;
    counts->made = made_;
    counts->freed = given_back_;
    counts->reused_numbers = reused_numbers_;
    counts->reused_blocks = reused_blocks_;
    counts->refused = refused_;
    counts->free_ignored = ignored_;
    counts->lost_blocks = lost_blocks_;
    counts->highest = highest_;
    counts->waiting = waiting_count_;
    counts->free_numbers = free_count_;
    counts->corner_top = corners_.top();
    counts->free_corners = corners_.free_units();
    counts->index_top = indices_.top();
    counts->free_indices = indices_.free_units();
}

}  // namespace
