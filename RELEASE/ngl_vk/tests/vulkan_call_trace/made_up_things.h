// The textures and meshes of a made-up game: made, changed and given back in a random order.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "ngl_vk.h"
#include "random_numbers.h"

class TextureShelf {
public:
    explicit TextureShelf(RandomNumbers &random) : random_(random) {}

    void fill()
    {
        for (int i = 0; i < 12; i++)
            add_flat();
        for (int i = 0; i < 3; i++)
            add_cube();
        color_table_ = make_flat(256, 256, 1);
    }
    // One of the things a game does with its textures between two frames.
    void change()
    {
        switch (random_.below(9)) {
        case 0: case 1: add_flat(); break;
        case 2: add_blocks(); break;
        case 3: add_cube(); break;
        case 4: rewrite(); break;
        case 5: give_back(flat_); break;
        case 6: give_back(cubes_); break;
        case 7: ngl_vk_texture_used(flat()); break;
        case 8: ask_for_impossible(); break;
        }
    }
    // So many small ones that the renderer has no number left and takes back the oldest.
    void fill_the_table()
    {
        ngl_vk_set_batched_textures(1);
        for (int i = 0; i < 2100; i++)
            keep(flat_, make_flat(1, 1, 1), 1, 1, 1);
    }
    void forget_all()
    {
        ngl_vk_forget();
        flat_.clear();
        cubes_.clear();
        fill();
    }
    uint32_t flat() const { return flat_.empty() ? 0 : flat_[random_.below((uint32_t)flat_.size())].number; }
    uint32_t cube() const { return cubes_.empty() ? 0 : cubes_[random_.below((uint32_t)cubes_.size())].number; }
    uint32_t color_table() const { return color_table_; }
    // The renderer took a texture's number for a new one (ngl_vk_set_texture_reuse).
    static void reused(uint32_t texture, void *shelf)
    {
        TextureShelf *self = (TextureShelf *)shelf;
        const auto has_number = [texture](const Texture &kept) { return kept.number == texture; };

        printf("texture %u was taken back\n", texture);
        self->flat_.erase(std::remove_if(self->flat_.begin(), self->flat_.end(), has_number), self->flat_.end());
        self->cubes_.erase(std::remove_if(self->cubes_.begin(), self->cubes_.end(), has_number), self->cubes_.end());
    }

private:
    struct Texture {
        uint32_t number, width, height, levels;
    };

    // The pixels of a texture and its smaller levels, or of a cube's six faces, one after another.
    class Pixels {
    public:
        void add(RandomNumbers &random, size_t bytes)
        {
            bytes_.emplace_back(bytes);
            random.fill_bytes(bytes_.back().data(), bytes);
            starts_.push_back(bytes_.back().data());
        }
        const void *const *starts() const { return starts_.data(); }

    private:
        std::vector<std::vector<uint8_t>> bytes_;
        std::vector<const void *> starts_;
    };

    static uint32_t levels_down_to_one(uint32_t width, uint32_t height)
    {
        uint32_t levels = 1;

        while (std::max(width, height) >> levels)
            levels++;
        return levels;
    }
    static void keep(std::vector<Texture> &shelf, uint32_t number, uint32_t width, uint32_t height, uint32_t levels)
    {
        printf("texture %u: %u x %u, %u levels\n", number, width, height, levels);
        if (number)
            shelf.push_back({ number, width, height, levels });
    }
    uint32_t make_flat(uint32_t width, uint32_t height, uint32_t levels)
    {
        Pixels pixels;

        for (uint32_t level = 0; level < levels; level++)
            pixels.add(random_, (size_t)std::max(1u, width >> level) * std::max(1u, height >> level) * 4);
        return levels == 1 ? ngl_vk_texture(pixels.starts()[0], width, height)
                           : ngl_vk_texture_levels(pixels.starts(), levels, width, height);
    }
    void add_flat()
    {
        const uint32_t width = random_.one_of(SIDES), height = random_.one_of(SIDES);
        const uint32_t levels = random_.chance(50) ? 1 : 1 + random_.below(levels_down_to_one(width, height));

        keep(flat_, make_flat(width, height, levels), width, height, levels);
    }
    void add_blocks()
    {
        static const uint32_t FORMATS[] = { NGL_VK_BLOCKS_BC1, NGL_VK_BLOCKS_BC2, NGL_VK_BLOCKS_BC3, NGL_VK_BLOCKS_BC7 };
        const uint32_t format = random_.one_of(FORMATS), width = 4u << random_.below(5), height = 4u << random_.below(5);
        const uint32_t levels = 1 + random_.below(levels_down_to_one(width, height));
        Pixels blocks;

        for (uint32_t level = 0; level < levels; level++) {
            const size_t across = (std::max(1u, width >> level) + 3) / 4, down = (std::max(1u, height >> level) + 3) / 4;

            blocks.add(random_, across * down * (format == NGL_VK_BLOCKS_BC1 ? 8 : 16));
        }
        keep(flat_, ngl_vk_texture_blocks(format, blocks.starts(), levels, width, height), width, height, levels);
    }
    void add_cube()
    {
        const uint32_t size = 1u << random_.below(7), levels = 1 + random_.below(levels_down_to_one(size, size));
        Pixels faces;

        for (uint32_t face = 0; face < levels * 6; face++) {
            const size_t side = std::max(1u, size >> face / 6);

            faces.add(random_, side * side * 4);
        }
        keep(cubes_, ngl_vk_texture_cube(faces.starts(), levels, size), size, size, levels);
    }
    void rewrite()
    {
        if (flat_.empty())
            return;
        const Texture texture = flat_[random_.below((uint32_t)flat_.size())];
        Pixels pixels;

        pixels.add(random_, (size_t)texture.width * texture.height * 4);
        printf("texture %u written again: %d\n", texture.number,
               ngl_vk_texture_rewrite(texture.number, pixels.starts()[0], texture.width, texture.height));
    }
    // What the renderer has to refuse.
    void ask_for_impossible()
    {
        const uint32_t no_format = 1000, no_texture = 60000;
        Pixels pixels;

        for (uint32_t face = 0; face < 5; face++)
            pixels.add(random_, 4 * 4 * 4);
        const void *const faces[6] = { pixels.starts()[0], pixels.starts()[1], pixels.starts()[2],
                                       pixels.starts()[3], pixels.starts()[4], nullptr };

        printf("refused: %u %u %u, %d %d\n", ngl_vk_texture_blocks(no_format, pixels.starts(), 1, 4, 4),
               ngl_vk_texture_cube(faces, 1, 4), ngl_vk_texture(pixels.starts()[0], 0, 4),
               ngl_vk_texture_rewrite(no_texture, pixels.starts()[0], 4, 4),
               ngl_vk_texture_rewrite(cube(), pixels.starts()[0], 4, 4));
        ngl_vk_texture_free(no_texture);
    }
    void give_back(std::vector<Texture> &shelf)
    {
        if (shelf.size() < 3)
            return;
        const size_t place = random_.below((uint32_t)shelf.size());

        ngl_vk_texture_free(shelf[place].number);
        shelf.erase(shelf.begin() + (ptrdiff_t)place);
    }

    static constexpr uint32_t SIDES[] = { 1, 2, 4, 8, 16, 32, 64, 100, 128, 256 };

    RandomNumbers &random_;
    std::vector<Texture> flat_, cubes_;
    uint32_t color_table_ = 0;
};

class MeshShelf {
public:
    struct Mesh {
        uint32_t number, corner_count, index_count;
    };

    explicit MeshShelf(RandomNumbers &random) : random_(random) {}

    void fill()
    {
        for (int i = 0; i < 8; i++)
            add();
    }
    void change()
    {
        if (random_.chance(60) || meshes_.size() < 4) {
            add();
        } else {
            const size_t place = random_.below((uint32_t)meshes_.size());

            ngl_vk_mesh_free(meshes_[place].number);
            meshes_.erase(meshes_.begin() + (ptrdiff_t)place);
        }
    }
    void forget_all()
    {
        ngl_vk_forget_meshes();
        meshes_.clear();
        fill();
    }
    // Everything is gone (ngl_vk_forget): start again.
    void start_again()
    {
        meshes_.clear();
        fill();
    }
    Mesh any() const { return meshes_[random_.below((uint32_t)meshes_.size())]; }
    // This frame's own corners for one of the meshes, as a figure moved by its bones has.
    uint32_t moved_corners(const Mesh &mesh) const
    {
        const std::vector<float> corners = make_corners(mesh.corner_count);

        return ngl_vk_frame_corners(corners.data(), mesh.corner_count);
    }

private:
    std::vector<float> make_corners(uint32_t count) const
    {
        std::vector<float> corners(count * NGL_VK_CORNER_FLOATS);

        for (uint32_t corner = 0; corner < count; corner++) {
            float *at = &corners[corner * NGL_VK_CORNER_FLOATS];
            uint8_t color[4];

            random_.fill(at, 3, -2.0f, 2.0f);           // its place
            random_.fill(at + 3, 4, -1.0f, 2.0f);       // its places on the texture and the light map
            random_.fill_bytes(color, sizeof color);
            memcpy(at + 7, color, sizeof color);
            random_.fill(at + 8, 3, -1.0f, 1.0f);       // its normal
        }
        return corners;
    }
    void add()
    {
        const uint32_t corner_count = 3 + random_.below(60), index_count = 3 * (1 + random_.below(40));
        const std::vector<float> corners = make_corners(corner_count);
        std::vector<uint16_t> indices(index_count);

        for (uint16_t &index : indices)
            index = (uint16_t)random_.below(corner_count);
        const uint32_t number = ngl_vk_mesh(corners.data(), corner_count, indices.data(), index_count);

        printf("mesh %u: %u corners, %u indices\n", number, corner_count, index_count);
        if (number)
            meshes_.push_back({ number, corner_count, index_count });
    }

    RandomNumbers &random_;
    std::vector<Mesh> meshes_;
};
