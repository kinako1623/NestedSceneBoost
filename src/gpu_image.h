#pragma once
#include <d3d11.h>

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>

#include "finder.h"

namespace nsb {

std::optional<uint64_t> cacheLimitBytes(const wchar_t* iniPath, bool useEnvironment = true);
const wchar_t* cacheIniPath();
bool saveCacheLimit(std::optional<unsigned> mib);

class Budget {
public:
    explicit Budget(uint64_t limit) : limit_(limit) {}
    bool take(uint64_t bytes) {
        std::lock_guard l(m_);
        if (used_ > limit_ || bytes > limit_ - used_) return false;
        used_ += bytes;
        return true;
    }
    void give(uint64_t bytes) {
        std::lock_guard l(m_);
        used_ -= bytes;
    }
    void setLimit(uint64_t limit) {
        std::lock_guard l(m_);
        limit_ = limit;
    }
    uint64_t used() {
        std::lock_guard l(m_);
        return used_;
    }

private:
    std::mutex m_;
    uint64_t limit_;
    uint64_t used_ = 0;
};

struct GpuImage {
    uint8_t head[136];
    ID3D11Texture2D* texture;
    uint64_t bytes;
};

extern std::atomic<uint64_t> transferred, returned;
std::shared_ptr<void> makeGpuImage(ID3D11Texture2D* source, const Found& f, ID3D11Texture2D** finished = nullptr);
bool isGpuImage(const void* image);

extern std::atomic<uint64_t> gpuImages, budgetFallbacks, createFallbacks;

}
