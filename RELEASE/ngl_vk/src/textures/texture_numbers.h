// Which texture numbers are in use, given back, or free.
//
// [acct2-bro] 2026-11-28 pools1128. A game that only makes textures gets 1, 2, 3 and so on until there are none left.
// It can also give a texture back (ngl_vk_texture_free), and it can ask that a new texture takes over the number of the
// one it named longest ago once every number is taken (ngl_vk_set_texture_reuse).
//
// Both wait for the GPU, which is counted in frames (FrameCommands::frame_being_built()). Only the frame before the one
// being built can still be on the GPU. But a list built in frame t is submitted as frame t, or as t and t + 1 (a debug
// picture, then the frame). So a number given back in frame t keeps its picture until frames t and t + 1 are both done,
// and a number last named in frame t can be taken over without a wait from frame t + 3 on.
//
// This class only keeps the books. The pictures themselves are TextureStore's.
#pragma once

#include <stdint.h>

#include "texture.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class TextureNumbers {
public:
    // At the start: no number is in use. false: no memory for the books.
    bool make();
    void destroy();

    // The numbers from 1 to this one have been given out since the start (or since forget_all()).
    uint32_t highest() const { return highest_; }
    // Of those: given back and free again, given back but maybe still on the GPU.
    uint32_t free_count() const { return free_count_; }
    uint32_t waiting_count() const { return waiting_count_; }
    // It has a texture that was not given back.
    bool is_live(uint32_t number) const;

    // ----- A new texture's number

    // A number that was given back, else the next one that was never used; 0 when there is none.
    uint32_t take();
    bool any_left() const { return highest_ < MAX_TEXTURES || free_count_ != 0; }
    // Then one of these two: the number has its texture now, or making it failed. A number used before then waits for
    // the next texture (true); one that was never used stays so (false).
    void made(uint32_t number);
    bool put_back(uint32_t number);

    // ----- The texture named longest ago

    // The game names a texture in this frame.
    void named(uint32_t number, uint64_t frame);
    uint64_t last_named(uint32_t number) const { return books_->last_named[number]; }
    // The live number named longest ago, not counting those the game never named or has named in this frame; 0 when
    // there is none. Never number 1: its set stands in for every draw without a texture.
    uint32_t named_longest_ago(uint64_t frame) const;

    // ----- Given back

    void give_back(uint32_t number, uint64_t frame);
    // A number whose last frames are done now, oldest first, free from here on; 0 when there is none.
    uint32_t free_next(uint64_t frame);

    // Every number unused again.
    void forget_all();

private:
    enum class State : uint8_t { live, waiting, free };
    struct Books {
        uint64_t last_named[MAX_TEXTURES + 1];      // the frame; 0: never
        uint64_t given_back_in[MAX_TEXTURES + 1];   // the frame, of a waiting number
        State state[MAX_TEXTURES + 1];
        uint32_t free_numbers[MAX_TEXTURES];        // the last one is given out first
        uint32_t waiting_numbers[MAX_TEXTURES];     // a ring: the oldest at waiting_first_
    };

    Books *books_ = nullptr;    // 58 KB, made at the start
    uint32_t highest_ = 0;
    uint32_t free_count_ = 0;
    uint32_t waiting_first_ = 0, waiting_count_ = 0;
};

}  // namespace
