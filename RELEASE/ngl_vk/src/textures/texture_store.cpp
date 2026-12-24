#include "texture_store.h"

#include <stdio.h>

#include <new>

#include "../ngl_vk_functions.h"
#include "../picture_formats.h"

namespace {

int TextureStore::make()
{
    textures_ = new (std::nothrow) Texture[MAX_TEXTURES + 1];
    if (textures_ && numbers_.make())
        return 0;
    fprintf(stderr, "[ngl_vk] no memory for the table of textures\n");
    return -1;
}

void TextureStore::destroy()
{
    for (uint32_t number = 1; number <= numbers_.highest(); number++)
        destroy_picture(&textures_[number]);
    grey_.destroy();
    numbers_.destroy();
    delete[] textures_;
    textures_ = nullptr;
    pictures_made_ = 0;
    bytes_held_ = 0;
    counts_ = {};
}

const Texture *TextureStore::flat_with_picture(uint32_t number) const
{
    return has_flat(number) && textures_[number].image.view ? &textures_[number] : nullptr;
}

// ----- Making textures

uint32_t TextureStore::make_flat(const void *const *levels, uint32_t level_count, uint32_t width, uint32_t height)
{
    TexturePixels pixels;

    if (!gpu_.device() || !levels || !levels[0] || !level_count || !width || !height || no_number_left())
        return refused();
    pixels.set_levels(levels, level_count, width, height, 0);
    return make_texture({ pixels, PICTURE_FORMAT, width, height, false, "texture" });
}

namespace {

// A block format: Vulkan's, and the bytes one of its blocks of 4 x 4 texels takes.
struct BlockFormat {
    VkFormat format;
    uint32_t block_bytes;
};

// [camoconv-1221] 2026-12-22: of an NGL_VK_BLOCKS_* number; VK_FORMAT_UNDEFINED for a number that is none of them. BC1
// is read with its one-bit alpha, as Direct3D reads it and as the game's CPU decoder does.
BlockFormat block_format_of(uint32_t number)
{
    switch (number) {
    case NGL_VK_BLOCKS_BC1:
        return { VK_FORMAT_BC1_RGBA_UNORM_BLOCK, 8 };
    case NGL_VK_BLOCKS_BC2:
        return { VK_FORMAT_BC2_UNORM_BLOCK, 16 };
    case NGL_VK_BLOCKS_BC3:
        return { VK_FORMAT_BC3_UNORM_BLOCK, 16 };
    case NGL_VK_BLOCKS_BC7:
        return { VK_FORMAT_BC7_UNORM_BLOCK, 16 };
    default:
        return { VK_FORMAT_UNDEFINED, 0 };
    }
}

}  // namespace

// [acct2-bro] 2026-11-23 c3camo v2; [camoconv-1221] 2026-12-22: BC1, BC2 and BC3 as well as BC7. Starting with block
// textures asked the GPU about BC7 only (GpuDevice::Features), so an older format is asked about here, when a texture
// of it is made.
uint32_t TextureStore::make_flat_of_blocks(uint32_t format, const void *const *levels, uint32_t level_count,
                                           uint32_t width, uint32_t height)
{
    const BlockFormat blocks = block_format_of(format);
    TexturePixels pixels;
    char kind[40];

    if (blocks.format == VK_FORMAT_UNDEFINED || !gpu_.device() || !gpu_.features().block_textures ||
        (format != NGL_VK_BLOCKS_BC7 && !gpu_.can_sample_blocks(blocks.format)) || !levels || !levels[0] ||
        !level_count || !width || !height || no_number_left())
        return refused();
    pixels.set_levels(levels, level_count, width, height, blocks.block_bytes);
    snprintf(kind, sizeof kind, "block texture (format %u)", format);
    return make_texture({ pixels, blocks.format, width, height, false, kind });
}

// [rexglue-native] 2026-11-09 rn34. Never batched: a level of a game has a few cubes at most.
uint32_t TextureStore::make_cube(const void *const *faces, uint32_t level_count, uint32_t size)
{
    TexturePixels pixels;

    if (!gpu_.device() || !faces || !level_count || !size || no_number_left())
        return refused();
    for (uint32_t face = 0; face < CUBE_FACES; face++)
        if (!faces[face])
            return refused();
    pixels.set_cube_levels(faces, level_count, size);
    return make_texture({ pixels, PICTURE_FORMAT, size, size, true, "cube" });
}

uint32_t TextureStore::make_texture(const NewTexture &wanted)
{
    const bool at_next_draw = !wanted.is_cube && uploads_.can_wait(wanted.pixels.bytes());

    if (!at_next_draw)
        last_frame_.finish();       // the copy uses the draws' command buffer and fence
    const uint32_t number = take_number();

    if (!number)
        return refused();
    Texture *const texture = &textures_[number];

    if (!fill(wanted, at_next_draw, texture)) {
        destroy_picture(texture);
        fprintf(stderr, "[ngl_vk] a %ux%u %s couldn't be made\n", wanted.width, wanted.height, wanted.kind);
        if (numbers_.put_back(number))
            show_grey(*texture);
        return refused();
    }
    numbers_.made(number);
    count_memory(texture);
    return number;
}

// The texture's image with its pixels in it (or left for the next draw), and its set pointing at it.
bool TextureStore::fill(const NewTexture &wanted, bool at_next_draw, Texture *texture)
{
    const VkPipelineStageFlags read_in = wanted.is_cube
        ? VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT
        : VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
    StagingBuffer staging(gpu_);

    if (!make_image(wanted, texture))
        return false;
    if (!at_next_draw && !(staging.fill(wanted.pixels) &&
                           uploads_.copy_now(staging, texture->image.handle, wanted.pixels, read_in)))
        return false;
    if (!texture->set && sets_.allocate(&texture->set) != VK_SUCCESS)
        return false;
    texture->has_smaller_levels = wanted.pixels.level_count() > 1;
    // (a cube is always read through the plain sampler)
    sets_.point(texture->set, samplers_.for_texture(texture->has_smaller_levels && !wanted.is_cube),
                texture->image.view);
    // last, so that a texture that failed above leaves nothing waiting for its image
    return !at_next_draw || uploads_.leave_for_next_draw(texture->image.handle, wanted.pixels);
}

bool TextureStore::make_image(const NewTexture &wanted, Texture *texture)
{
    const VkImageUsageFlags usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    const uint32_t levels = wanted.pixels.level_count();

    texture->picture = ++pictures_made_;
    texture->is_cube = wanted.is_cube;
    return (wanted.is_cube ? gpu_.make_cube(wanted.width, levels, wanted.format, usage, &texture->image)
                           : gpu_.make_image(wanted.width, wanted.height, levels, wanted.format, usage,
                                             &texture->image)) == 0;
}

void TextureStore::count_memory(Texture *texture)
{
    VkMemoryRequirements needs;

    vkGetImageMemoryRequirements(gpu_.device(), texture->image.handle, &needs);
    texture->bytes = needs.size;
    bytes_held_ += needs.size;
}

bool TextureStore::rewrite(uint32_t number, const void *pixels, uint32_t width, uint32_t height)
{
    const Texture *const texture = flat_with_picture(number);
    TexturePixels level;

    if (!gpu_.device() || !pixels || !width || !height || !texture)
        return false;
    level.set_levels(&pixels, 1, width, height, 0);
    if (uploads_.can_wait(level.bytes()))
        return uploads_.leave_for_next_draw(texture->image.handle, level);
    last_frame_.finish();       // the copy uses the draws' command buffer and fence
    StagingBuffer staging(gpu_);

    return staging.fill(level) &&
           uploads_.copy_now(staging, texture->image.handle, level,
                             VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
}

void TextureStore::ask_for_blocks(bool on, bool borrowed_device_has_it)
{
    blocks_asked_for_ = on;
    borrowed_device_has_blocks_ = borrowed_device_has_it;
}

// ----- Numbers

uint32_t TextureStore::refused()
{
    counts_.refused++;
    return 0;
}

// Every number has a texture that stays: asked before anything is made for a new one.
bool TextureStore::no_number_left()
{
    if (numbers_.any_left() || reused_)
        return false;
    counts_.refused_full++;
    return true;
}

// The number for a new texture: a free one, or else (ngl_vk_set_texture_reuse) that of the texture named longest ago
// that the frame being built has not named. Its owner is told first, then its picture is destroyed. 0 when there is
// none.
uint32_t TextureStore::take_number()
{
    const uint64_t frame = commands_.frame_being_built();
    uint32_t number = numbers_.take();

    if (number)
        return number;
    if (reused_ && !commands_.recording_frame() && !commands_.game_frame_open())
        number = numbers_.named_longest_ago(frame);
    if (!number) {
        counts_.refused_full++;
        return 0;
    }
    // named in one of the two frames before this one, so the GPU may still draw it (texture_numbers.h)
    if (numbers_.last_named(number) + 3 > frame && commands_.frame_pending()) {
        last_frame_.finish();
        counts_.reuse_waits++;
    }
    reused_(number, reused_user_);
    destroy_picture(&textures_[number]);
    show_grey(textures_[number]);
    counts_.reused++;
    return number;
}

void TextureStore::give_back(uint32_t number)
{
    if (!gpu_.device() || number < 2 || !numbers_.is_live(number)) {
        counts_.free_ignored++;
        return;
    }
    numbers_.give_back(number, commands_.frame_being_built());
    counts_.freed++;
}

void TextureStore::set_reuse(ngl_vk_texture_reused_fn reused, void *user)
{
    reused_ = reused;
    reused_user_ = user;
    // (before a frame needs the grey picture: making it waits for the last one)
    if (reused && gpu_.device() && !commands_.recording_frame() && !commands_.game_frame_open())
        make_grey();
}

ngl_vk_texture_counts TextureStore::counts() const
{
    ngl_vk_texture_counts counts = counts_;

    counts.room = MAX_TEXTURES;
    counts.highest = numbers_.highest();
    counts.waiting = numbers_.waiting_count();
    counts.made = numbers_.highest() - numbers_.free_count();
    counts.bytes = bytes_held_;
    return counts;
}

void TextureStore::collect()
{
    if (!numbers_.waiting_count() || commands_.frame_pending() || commands_.game_frame_open())
        return;
    make_grey();
    while (const uint32_t number = numbers_.free_next(commands_.frame_being_built())) {
        destroy_picture(&textures_[number]);
        show_grey(textures_[number]);
    }
}

void TextureStore::forget_all()
{
    for (uint32_t number = 1; number <= numbers_.highest(); number++)
        destroy_picture(&textures_[number]);
    numbers_.forget_all();
    uploads_.forget_all();
}

uint32_t TextureStore::use_new_sampler()
{
    uint32_t pointed = 0;

    for (uint32_t number = 1; number <= numbers_.highest(); number++) {
        const Texture *const texture = flat_with_picture(number);

        if (!texture || !texture->has_smaller_levels)
            continue;
        sets_.point(texture->set, samplers_.for_texture(true), texture->image.view);
        pointed++;
    }
    return pointed;
}

// ----- The pictures themselves

// The image with its view and memory, and any pixels still waiting for it. No frame may be reading it. The set stays.
void TextureStore::destroy_picture(Texture *texture)
{
    const VkDescriptorSet set = texture->set;

    uploads_.forget(texture->image.handle);
    gpu_.destroy(&texture->image);
    bytes_held_ -= texture->bytes;
    *texture = Texture();
    texture->set = set;
}

// A number without a texture shows grey. No frame may be using its set.
void TextureStore::show_grey(const Texture &texture) const
{
    sets_.point(texture.set, samplers_.plain(), grey_.view());      // (nothing without a set or the grey picture)
}

// Made once, when textures can first be given back.
bool TextureStore::make_grey()
{
    const VkClearColorValue grey = { { 0.5f, 0.5f, 0.5f, 1.0f } };

    if (grey_.view())
        return true;
    if (!gpu_.device() || commands_.game_frame_open())
        return false;
    last_frame_.finish();
    if (grey_.make(SolidPicture::Shape::flat, grey,
                   VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT))
        return true;
    grey_.destroy();
    fprintf(stderr, "[ngl_vk] the grey picture for given-back textures couldn't be made\n");
    return false;
}

}  // namespace
