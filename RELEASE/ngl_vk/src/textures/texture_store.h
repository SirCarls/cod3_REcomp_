// The textures games make: each has a number, an image on the GPU and a descriptor set that hands it to the shaders.
//
// A texture is flat (four-byte texels, or a block format) or a cube; all three are made by one procedure
// (make_texture()). Which numbers are free is TextureNumbers' matter, and how the pixels reach the image is
// TextureUploads'.
//
// A number whose texture was given back shows a grey picture until it gets a new one, so that a stray draw with an old
// number shows grey instead of reading freed memory.
#pragma once

#include <stdint.h>

#include "../device/frame_commands.h"
#include "../device/gpu_device.h"
#include "../device/last_frame.h"
#include "../vulkan_types.h"
#include "ngl_vk.h"
#include "picture_sets.h"
#include "samplers.h"
#include "solid_picture.h"
#include "texture.h"
#include "texture_numbers.h"
#include "texture_pixels.h"
#include "texture_uploads.h"

namespace {  // private to the renderer's one object file (docs/MODULE-MAP.md, "One object file, as today")

class TextureStore {
public:
    constexpr TextureStore(GpuDevice &gpu, FrameCommands &commands, LastFrame &last_frame, PictureSets &sets,
                           Samplers &samplers, TextureUploads &uploads)
        : gpu_(gpu), commands_(commands), last_frame_(last_frame), sets_(sets), samplers_(samplers), uploads_(uploads),
          grey_(gpu, commands) {}

    // At the start, before any texture: room for all of them. 0, or -1 (said on stderr).
    int make();
    // At ngl_vk_shutdown, with the GPU idle and the device still there. Their sets go with the pool; what the game
    // asked for (reuse, block formats) stays.
    void destroy();

    // ----- What draws ask

    // A texture was made with this number. (It may have been given back since: then its set shows the grey picture.)
    bool has(uint32_t number) const { return number && number <= numbers_.highest(); }
    bool has_flat(uint32_t number) const { return has(number) && !textures_[number].is_cube; }
    bool has_cube(uint32_t number) const { return has(number) && textures_[number].is_cube; }
    // The set of a number there is.
    VkDescriptorSet set(uint32_t number) const { return textures_[number].set; }
    // The texture, when it is flat and has a picture now, else nullptr: for those who read it their own way.
    const Texture *flat_with_picture(uint32_t number) const;

    // ----- Making textures. Each gives the number, 0 when it can't be made (counted, and most often said on stderr).

    uint32_t make_flat(const void *const *levels, uint32_t level_count, uint32_t width, uint32_t height);
    // format: NGL_VK_BLOCKS_*
    uint32_t make_flat_of_blocks(uint32_t format, const void *const *levels, uint32_t level_count, uint32_t width,
                                 uint32_t height);
    uint32_t make_cube(const void *const *faces, uint32_t level_count, uint32_t size);

    // [waw-decomp] 2026-11-10: new pixels for a flat texture of one level. Batched, they wait like a new texture's and
    // are copied in the order asked, so after the texture's own first pixels when those still wait.
    bool rewrite(uint32_t number, const void *pixels, uint32_t width, uint32_t height);

    // [acct2-bro] 2026-11-23 c3camo v2: whether the game will make textures of blocks (asked before the start), and
    // whether a borrowed device has textureCompressionBC on.
    void ask_for_blocks(bool on, bool borrowed_device_has_it);
    bool blocks_asked_for() const { return blocks_asked_for_; }
    bool blocks_on_borrowed_device() const { return blocks_asked_for_ && borrowed_device_has_blocks_; }

    // ----- Giving textures back (texture_numbers.h says when their numbers are free again)

    void give_back(uint32_t number);
    void named(uint32_t number) { numbers_.named(number, commands_.frame_being_built()); }
    // reused: told of each texture whose number is about to be taken over; NULL: nothing is taken over.
    void set_reuse(ngl_vk_texture_reused_fn reused, void *user);
    ngl_vk_texture_counts counts() const;
    uint32_t highest_number() const { return numbers_.highest(); }

    // At the start of a frame, with the last one finished: destroys what was given back long enough ago.
    void collect();
    // Every texture, at once. The last frame must be finished.
    void forget_all();

    // [rexglue-native thread2] 2026-12-01 aniso-live: points the sets of all flat textures with smaller levels again,
    // because Samplers has another sampler for them; gives how many. No frame may be on its way.
    uint32_t use_new_sampler();

private:
    struct NewTexture {
        const TexturePixels &pixels;
        VkFormat format;
        uint32_t width, height;
        bool is_cube;
        const char *kind;       // for the message when it can't be made
    };

    uint32_t make_texture(const NewTexture &wanted);
    bool fill(const NewTexture &wanted, bool at_next_draw, Texture *texture);
    bool make_image(const NewTexture &wanted, Texture *texture);
    void count_memory(Texture *texture);
    uint32_t refused();
    bool no_number_left();
    uint32_t take_number();

    void destroy_picture(Texture *texture);
    void show_grey(const Texture &texture) const;
    bool make_grey();

    GpuDevice &gpu_;
    FrameCommands &commands_;
    LastFrame &last_frame_;
    PictureSets &sets_;
    Samplers &samplers_;
    TextureUploads &uploads_;

    TextureNumbers numbers_;
    Texture *textures_ = nullptr;       // by number, 0 to MAX_TEXTURES; made at the start
    uint64_t pictures_made_ = 0;
    uint64_t bytes_held_ = 0;
    SolidPicture grey_;
    ngl_vk_texture_counts counts_ = {};     // of what happened; counts() adds what there is

    ngl_vk_texture_reused_fn reused_ = nullptr;
    void *reused_user_ = nullptr;
    bool blocks_asked_for_ = false, borrowed_device_has_blocks_ = false;
};

}  // namespace
