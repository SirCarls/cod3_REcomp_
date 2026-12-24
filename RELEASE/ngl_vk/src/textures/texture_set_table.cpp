#include "texture_set_table.h"

#include <new>

namespace {

VkResult TextureSetTable::make(uint32_t rows)
{
    entries_ = new (std::nothrow) Entry[rows * NUMBERS];
    if (!entries_)
        return VK_ERROR_OUT_OF_HOST_MEMORY;
    rows_ = rows;
    return sets_.make(rows * NUMBERS);
}

void TextureSetTable::destroy()
{
    sets_.destroy();
    delete[] entries_;
    entries_ = nullptr;
    rows_ = 0;
}

VkDescriptorSet TextureSetTable::set(uint32_t row, uint32_t number)
{
    Entry &wanted = entry(row, number);

    if (!wanted.set)
        sets_.allocate(&wanted.set);
    return wanted.set;
}

bool TextureSetTable::is_pointed(uint32_t row, uint32_t number, const Texture &texture) const
{
    return entry(row, number).picture == texture.picture;
}

void TextureSetTable::point(uint32_t row, uint32_t number, const Texture &texture, VkSampler sampler)
{
    Entry &wanted = entry(row, number);

    sets_.point(wanted.set, sampler, texture.image.view);
    wanted.picture = texture.picture;
}

void TextureSetTable::point_all_again()
{
    for (uint32_t i = 0; i < rows_ * NUMBERS; i++)
        entries_[i].picture = 0;
}

}  // namespace
