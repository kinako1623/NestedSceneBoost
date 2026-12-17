#pragma once
#include <windows.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <span>

namespace nsb {

class Image {
public:
    static std::optional<Image> fromModule(HMODULE m);
    static std::optional<Image> fromFile(const wchar_t* path);
    Image copy() const;
    const uint8_t* at(uint32_t rva) const { return rva < size_ ? base_ + rva : nullptr; }
    std::span<const uint8_t> section(const char* name) const;
    uint32_t rva(const void* p) const { return static_cast<uint32_t>(static_cast<const uint8_t*>(p) - base_); }
    uint32_t size() const { return size_; }
    uint64_t va(uint32_t rva) const { return ptrBase_ + rva; }
    uint32_t rvaOfVa(uint64_t v) const { return static_cast<uint32_t>(v - ptrBase_); }

private:
    static std::optional<Image> make(const uint8_t* base, bool relocated, std::shared_ptr<void> owner);
    const uint8_t* base_ = nullptr;
    uint32_t size_ = 0;
    uint64_t ptrBase_ = 0;
    std::shared_ptr<void> owner_;
};

}
