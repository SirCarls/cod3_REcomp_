// The trace of the Vulkan calls a program makes: each call as one line of text, the same for the same call whatever
// addresses the driver gave out, since every handle is written as its number in the order it was made.
//
// The calls are cut into pieces: a piece ends with each batch handed to the GPU. The trace file has one line per
// piece (how many calls, and a hash of their text and of the data the GPU will read), small enough to keep for
// thousands of frames. The text itself is written, to the trace file's name with ".text", only for the pieces asked
// for (VULKAN_TRACE_TEXT=FIRST-LAST), such as the first one that differs between two traces.
#pragma once

#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <map>
#include <string>
#include <utility>

// A hash of a run of bytes. Four words are taken side by side, because the memory of a whole frame goes through here.
inline uint64_t hash_of_bytes(const void *data, size_t size, uint64_t start = 0)
{
    const unsigned char *bytes = (const unsigned char *)data;
    const uint64_t factor = 0xFF51AFD7ED558CCDull;
    uint64_t lanes[4] = { start ^ size, 0x9E3779B97F4A7C15ull, 0xC2B2AE3D27D4EB4Full, 0x165667B19E3779F9ull };

    for (; size >= sizeof lanes; size -= sizeof lanes, bytes += sizeof lanes) {
        for (int lane = 0; lane < 4; lane++) {
            uint64_t word;

            memcpy(&word, bytes + lane * sizeof word, sizeof word);
            lanes[lane] = (lanes[lane] ^ word) * factor;
            lanes[lane] ^= lanes[lane] >> 32;
        }
    }
    uint64_t hash = lanes[0];

    for (int lane = 1; lane < 4; lane++)
        hash = (hash ^ hash >> 29 ^ lanes[lane]) * factor;
    for (; size; size--, bytes++) {
        hash = (hash ^ *bytes) * factor;
        hash ^= hash >> 32;
    }
    return hash ^ hash >> 29;
}

class CallTrace {
public:
    CallTrace()
    {
        const char *path = getenv("VULKAN_TRACE");
        const char *text_pieces = getenv("VULKAN_TRACE_TEXT");

        if (!path || !*path)
            return;
        pieces_file_ = fopen(path, "w");
        if (text_pieces && sscanf(text_pieces, "%lu-%lu", &first_text_piece_, &last_text_piece_) >= 1) {
            if (last_text_piece_ < first_text_piece_)
                last_text_piece_ = first_text_piece_;
            text_file_ = fopen((std::string(path) + ".text").c_str(), "w");
        }
    }
    ~CallTrace()
    {
        if (calls_)
            end_piece("the program's end");
        if (pieces_file_)
            fclose(pieces_file_);
        if (text_file_)
            fclose(text_file_);
    }

    // ----- One call: its name, what it is given, what it gives back

    void begin_call(const char *name) { line_ = name; }
    void end_call()
    {
        calls_++;
        add_line(line_);
    }

    void number(const char *name, long long value) { printed(name, "%lld", value); }
    void number(const char *name, unsigned long long value) { printed(name, "%llu", value); }
    void number(const char *name, unsigned value) { number(name, (unsigned long long)value); }
    void number(const char *name, int value) { number(name, (long long)value); }
    void number(const char *name, bool value) { number(name, (long long)value); }
    void real(const char *name, double value) { printed(name, "%.17g", value); }
    void none(const char *name) { printed(name, "%s", "none"); }
    void text(const char *name, const char *value) { printed(name, "\"%s\"", value ? value : ""); }
    void bytes(const char *name, const void *data, size_t size)
    {
        if (!data)
            none(name);
        else if (size > 64)
            printed(name, "%zu bytes, hash %016" PRIx64, size, hash_of_bytes(data, size));
        else {
            printed(name, "%s", "bytes ");
            for (size_t i = 0; i < size; i++)
                print("%02x", ((const unsigned char *)data)[i]);
        }
    }
    void open(const char *name) { print(" %s={", name); }
    void close() { line_ += " }"; }

    // ----- Handles, numbered per kind in the order they were made

    void handle(const char *name, const char *kind, uint64_t value)
    {
        if (!value)
            none(name);
        else
            printed(name, "%s %lu", kind, number_of(kind, value));
    }
    void new_handle(const char *kind, uint64_t value)
    {
        const unsigned long number = ++made_[kind];

        numbers_[std::make_pair(kind_of(kind), value)] = number;
        print(" made %s %lu", kind, number);
    }
    unsigned long number_of(const char *kind, uint64_t value)
    {
        auto found = numbers_.find(std::make_pair(kind_of(kind), value));

        if (found == numbers_.end())            // not made through a traced call: numbered as it is met
            found = numbers_.emplace(std::make_pair(kind_of(kind), value), ++made_[kind]).first;
        return found->second;
    }

    // ----- Pieces

    // A line that is not a call: what is in the memory the GPU is about to read. (It may come inside a call.)
    void remark(const std::string &line) { add_line(line); }
    void end_piece(const char *ended_by)
    {
        if (pieces_file_)
            fprintf(pieces_file_, "piece %lu: %lu calls, hash %016" PRIx64 ", ended by %s\n", piece_, calls_, hash_,
                    ended_by);
        piece_++;
        calls_ = 0;
        hash_ = 0;
    }

private:
    template <typename... Values> void print(const char *format, Values... values)
    {
        char buffer[512];

        snprintf(buffer, sizeof buffer, format, values...);
        line_ += buffer;
    }
    template <typename... Values> void printed(const char *name, const char *format, Values... values)
    {
        print(" %s=", name);
        print(format, values...);
    }
    int kind_of(const char *kind)
    {
        auto found = kinds_.find(kind);

        return found != kinds_.end() ? found->second : kinds_.emplace(kind, (int)kinds_.size()).first->second;
    }
    void add_line(const std::string &line)
    {
        hash_ = hash_of_bytes(line.data(), line.size(), hash_);
        if (text_file_ && piece_ >= first_text_piece_ && piece_ <= last_text_piece_)
            fprintf(text_file_, "%lu %s\n", piece_, line.c_str());
    }

    FILE *pieces_file_ = nullptr, *text_file_ = nullptr;
    unsigned long first_text_piece_ = 0, last_text_piece_ = 0;
    std::string line_;
    unsigned long piece_ = 1, calls_ = 0;
    uint64_t hash_ = 0;
    std::map<std::string, int> kinds_;
    std::map<std::string, unsigned long> made_;
    std::map<std::pair<int, uint64_t>, unsigned long> numbers_;
};
