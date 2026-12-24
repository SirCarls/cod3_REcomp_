// Which way the scene's depth runs: standard, 0 near and 1 far, or reversed, 1 near and 0 far, which leaves more of a
// float's precision for the distance ([rexglue-native thread2] 2026-11-24 rz; ngl_vk_set_reversed_depth).
//
// The choice is the game's. It is a setting, so it stays across ngl_vk_shutdown, as MSAA's does. The direction in use
// is the one the pipelines were made for. The two differ only from the game's call until the next draw, which makes
// the pipelines again (apply_reversed_depth), so everything that is recorded asks for the direction in use. In
// standard depth every answer here is what the renderer did before there was a choice, value for value.
//
// (The sun's shadow maps are not the scene's depth. They are standard either way.)
#pragma once

#include <stdint.h>

#include "../vulkan_types.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class DepthDirection {
public:
    // The specialization constant the depth-reading shaders flip on (dof_mix, tint, effect_back, glow_first,
    // bloom_first, mesh.vert and mesh.frag: `layout(constant_id = 1) const int REVERSED_DEPTH = 0`). ID 0 is
    // mesh.frag's MSAA_SAMPLES (msaa_twin).
    static constexpr uint32_t SHADER_CONSTANT_ID = 1;

    // ----- The game's choice

    void choose(bool reversed) { chosen_reversed_ = reversed; }
    bool chosen_reversed() const { return chosen_reversed_; }

    // ----- What the pipelines were made for

    bool is_reversed() const { return reversed_; }
    bool change_is_waiting() const { return chosen_reversed_ != reversed_; }
    // The pipelines are about to be made for the choice.
    void use_the_choice() { reversed_ = chosen_reversed_; }
    // They couldn't be made: this direction stays, and is the choice again.
    void stay(bool reversed) { chosen_reversed_ = reversed_ = reversed; }

    // ----- What follows from the direction in use

    // The specialization of a shader stage that reads or writes the scene's depth. nullptr in standard depth: the
    // shaders' default.
    const VkSpecializationInfo *shader_constants() const;
    // The scene's depth test: nearer or level passes.
    VkCompareOp nearer_or_level() const
    {
        return reversed_ ? VK_COMPARE_OP_GREATER_OR_EQUAL : VK_COMPARE_OP_LESS_OR_EQUAL;
    }
    // The opposite, for what only shows behind the scene.
    VkCompareOp farther_or_level() const
    {
        return reversed_ ? VK_COMPARE_OP_LESS_OR_EQUAL : VK_COMPARE_OP_GREATER_OR_EQUAL;
    }
    // The scene's far end, which its depth (and the effect layer's) is cleared to.
    float far_end() const { return reversed_ ? 0.0f : 1.0f; }
    // The constant depth bias, in steps of the depth format, that pulls a decal one step toward the eye.
    float bias_toward_the_eye() const { return reversed_ ? 1.0f : -1.0f; }

private:
    bool chosen_reversed_ = false, reversed_ = false;
};

}  // namespace
