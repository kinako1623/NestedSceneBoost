#include "rtti.h"

#include <algorithm>
#include <cstring>
#include <string>

namespace nsb {

static uint32_t u32(const uint8_t* p) { uint32_t v; memcpy(&v, p, 4); return v; }

std::optional<uint32_t> vftableOf(const Image& img, std::string_view name) {
    std::string needle(name); needle.push_back('\0');
    auto data = img.section(".data"), rdata = img.section(".rdata");
    if (data.empty() || rdata.empty()) return std::nullopt;
    for (auto it = data.begin();;) {
        it = std::search(it, data.end(), needle.begin(), needle.end());
        if (it == data.end()) return std::nullopt;
        uint32_t td = img.rva(&*it) - 16;
        ++it;
        for (size_t o = 12; o + 12 <= rdata.size(); o += 4) {
            if (u32(&rdata[o]) != td) continue;
            const uint8_t* col = &rdata[o - 12];
            uint32_t colRva = img.rva(col);
            if (u32(col) != 1 || u32(col + 4) != 0 || u32(col + 20) != colRva) continue;
            uint64_t colVa = img.va(colRva);
            for (size_t q = 0; q + 8 <= rdata.size(); q += 8) {
                uint64_t v; memcpy(&v, &rdata[q], 8);
                if (v == colVa) return img.rva(&rdata[q]) + 8;
            }
        }
    }
}

}
