#pragma once
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "pe.h"

namespace nsb {

using Captures = std::unordered_map<std::string, int64_t>;

struct Pattern {
    enum Kind { Rel32, Disp8, Disp32 };
    struct Cap { std::string name; size_t off; Kind kind; };
    std::vector<uint8_t> bytes;
    std::vector<bool> fixed;
    std::vector<Cap> caps;
    bool ok = true;

    static Pattern parse(std::string_view s);
};

std::optional<Captures> matchAt(const uint8_t* m, uint32_t rva, const Pattern& p);
std::optional<Captures> match(const Image& img, uint32_t rva, const Pattern& p);
std::vector<uint32_t> scan(const Image& img, std::span<const uint8_t> range, const Pattern& p);

}
