// Repeatable random numbers: the same start number always gives the same numbers, on every machine.
#pragma once

#include <cstddef>
#include <cstdint>

class RandomNumbers {
public:
    explicit RandomNumbers(uint64_t start) : state_(start * 0x9E3779B97F4A7C15ull + 0x2545F4914F6CDD1Dull) {}

    // 0 to limit - 1
    uint32_t below(uint32_t limit) { return (uint32_t)((next() >> 32) * limit >> 32); }
    bool chance(uint32_t percent) { return below(100) < percent; }
    float between(float low, float high) { return low + (high - low) * ((float)below(4097) / 4096.0f); }
    void fill(float *numbers, size_t count, float low, float high)
    {
        for (size_t i = 0; i < count; i++)
            numbers[i] = between(low, high);
    }
    void fill_bytes(uint8_t *bytes, size_t count)
    {
        for (size_t i = 0; i < count; i++)
            bytes[i] = (uint8_t)(next() >> 56);
    }
    template <typename Value, size_t COUNT> Value one_of(const Value (&choices)[COUNT])
    {
        return choices[below((uint32_t)COUNT)];
    }

private:
    uint64_t next()
    {
        state_ ^= state_ << 13;
        state_ ^= state_ >> 7;
        state_ ^= state_ << 17;
        return state_;
    }

    uint64_t state_;
};
