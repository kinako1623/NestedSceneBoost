#include "pe.h"

#include <cstdlib>
#include <cstring>

namespace nsb {

std::optional<Image> Image::make(const uint8_t* base, bool relocated, std::shared_ptr<void> owner) {
    auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
    if (dos->e_magic != IMAGE_DOS_SIGNATURE) return std::nullopt;
    auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return std::nullopt;
    Image i;
    i.base_ = base;
    i.size_ = nt->OptionalHeader.SizeOfImage;
    i.ptrBase_ = relocated ? reinterpret_cast<uint64_t>(base) : nt->OptionalHeader.ImageBase;
    i.owner_ = std::move(owner);
    return i;
}

std::optional<Image> Image::fromModule(HMODULE m) {
    return make(reinterpret_cast<const uint8_t*>(m), true, nullptr);
}

std::optional<Image> Image::fromFile(const wchar_t* path) {
    HMODULE m = LoadLibraryExW(path, nullptr, LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!m) return std::nullopt;
    std::shared_ptr<void> owner(m, [](void* h) { FreeLibrary(static_cast<HMODULE>(h)); });
    auto base = reinterpret_cast<const uint8_t*>(reinterpret_cast<uintptr_t>(m) & ~uintptr_t(3));
    return make(base, false, std::move(owner));
}

Image Image::copy() const {
    Image i = *this;
    i.owner_.reset(malloc(size_), free);
    memcpy(i.owner_.get(), base_, size_);
    i.base_ = static_cast<const uint8_t*>(i.owner_.get());
    return i;
}

std::span<const uint8_t> Image::section(const char* name) const {
    auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base_ + reinterpret_cast<const IMAGE_DOS_HEADER*>(base_)->e_lfanew);
    auto sec = IMAGE_FIRST_SECTION(nt);
    for (unsigned n = 0; n < nt->FileHeader.NumberOfSections; ++n)
        if (strncmp(reinterpret_cast<const char*>(sec[n].Name), name, 8) == 0)
            return {base_ + sec[n].VirtualAddress, sec[n].Misc.VirtualSize};
    return {};
}

}
