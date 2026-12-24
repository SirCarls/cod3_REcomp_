#include "texture_numbers.h"

#include <string.h>

#include <new>

namespace {

bool TextureNumbers::make()
{
    books_ = new (std::nothrow) Books();
    return books_ != nullptr;
}

void TextureNumbers::destroy()
{
    delete books_;
    *this = TextureNumbers();
}

bool TextureNumbers::is_live(uint32_t number) const
{
    return number && number <= highest_ && books_->state[number] == State::live;
}

uint32_t TextureNumbers::take()
{
    if (free_count_) {
        const uint32_t number = books_->free_numbers[--free_count_];

        books_->state[number] = State::live;
        return number;
    }
    return highest_ < MAX_TEXTURES ? highest_ + 1 : 0;
}

void TextureNumbers::made(uint32_t number)
{
    if (number > highest_)      // (one that was used before is below it)
        highest_ = number;
    books_->state[number] = State::live;
    books_->last_named[number] = 0;
}

bool TextureNumbers::put_back(uint32_t number)
{
    books_->last_named[number] = 0;
    if (number > highest_)
        return false;
    books_->state[number] = State::free;
    books_->free_numbers[free_count_++] = number;
    return true;
}

void TextureNumbers::named(uint32_t number, uint64_t frame)
{
    if (is_live(number))
        books_->last_named[number] = frame;
}

uint32_t TextureNumbers::named_longest_ago(uint64_t frame) const
{
    uint32_t oldest = 0;

    for (uint32_t number = 2; number <= highest_; number++) {
        const uint64_t named = books_->last_named[number];

        if (books_->state[number] != State::live || !named || named >= frame)
            continue;
        if (!oldest || named < books_->last_named[oldest])
            oldest = number;
    }
    return oldest;
}

void TextureNumbers::give_back(uint32_t number, uint64_t frame)
{
    books_->state[number] = State::waiting;
    books_->given_back_in[number] = frame;
    books_->last_named[number] = 0;
    books_->waiting_numbers[(waiting_first_ + waiting_count_++) % MAX_TEXTURES] = number;
}

uint32_t TextureNumbers::free_next(uint64_t frame)
{
    if (!waiting_count_)
        return 0;
    const uint32_t number = books_->waiting_numbers[waiting_first_];    // (when the oldest has to wait, all have)

    if (books_->given_back_in[number] + 2 > frame)
        return 0;
    waiting_first_ = (waiting_first_ + 1) % MAX_TEXTURES;
    waiting_count_--;
    books_->state[number] = State::free;
    books_->free_numbers[free_count_++] = number;
    return number;
}

void TextureNumbers::forget_all()
{
    memset(books_, 0, sizeof *books_);
    highest_ = 0;
    free_count_ = waiting_first_ = waiting_count_ = 0;
}

}  // namespace
