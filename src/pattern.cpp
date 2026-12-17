#include "pattern.h"

#include <cstring>

namespace nsb {

Pattern Pattern::parse(std::string_view s) {
    Pattern p;
    size_t i = 0;
    while (i < s.size()) {
        if (s[i] == ' ') { ++i; continue; }
        size_t e = s.find(' ', i);
        if (e == std::string_view::npos) e = s.size();
        std::string t(s.substr(i, e - i));
        i = e;
        if (t == "??") {
            p.bytes.push_back(0); p.fixed.push_back(false);
        } else if (t.size() == 2 && isxdigit((uint8_t)t[0]) && isxdigit((uint8_t)t[1])) {
            p.bytes.push_back((uint8_t)std::stoul(t, nullptr, 16)); p.fixed.push_back(true);
        } else if (t.size() > 2 && t.front() == '{' && t.back() == '}') {
            size_t c = t.find(':');
            std::string kind = c == std::string::npos ? "" : t.substr(c + 1, t.size() - c - 2);
            Kind k = kind == "rel32" ? Rel32 : kind == "disp8" ? Disp8 : kind == "disp32" ? Disp32 : (Kind)-1;
            if (k == (Kind)-1) { p.ok = false; return p; }
            p.caps.push_back({t.substr(1, c - 1), p.bytes.size(), k});
            size_t n = k == Disp8 ? 1 : 4;
            p.bytes.insert(p.bytes.end(), n, 0);
            p.fixed.insert(p.fixed.end(), n, false);
        } else {
            p.ok = false; return p;
        }
    }
    return p;
}

std::optional<Captures> matchAt(const uint8_t* m, uint32_t rva, const Pattern& p) {
    if (!p.ok || p.bytes.empty()) return std::nullopt;
    for (size_t i = 0; i < p.bytes.size(); ++i)
        if (p.fixed[i] && m[i] != p.bytes[i]) return std::nullopt;
    Captures c;
    for (auto& cap : p.caps) {
        const uint8_t* q = m + cap.off;
        if (cap.kind == Pattern::Disp8) { c[cap.name] = (int8_t)*q; continue; }
        int32_t v; memcpy(&v, q, 4);
        c[cap.name] = cap.kind == Pattern::Rel32 ? int64_t(rva + cap.off + 4) + v : v;
    }
    return c;
}

std::optional<Captures> match(const Image& img, uint32_t rva, const Pattern& p) {
    if (uint64_t(rva) + p.bytes.size() > img.size()) return std::nullopt;
    return matchAt(img.at(rva), rva, p);
}

std::vector<uint32_t> scan(const Image& img, std::span<const uint8_t> range, const Pattern& p) {
    std::vector<uint32_t> r;
    if (!p.ok || range.size() < p.bytes.size()) return r;
    uint32_t base = img.rva(range.data());
    for (size_t i = 0; i + p.bytes.size() <= range.size(); ++i)
        if (match(img, base + (uint32_t)i, p)) r.push_back(base + (uint32_t)i);
    return r;
}

}
