#include <wrl/client.h>

#include <cstring>
#include <vector>

#include "gpu_image.h"
#include "hook.h"
#include "log.h"

using Microsoft::WRL::ComPtr;

namespace nsb {

namespace {

struct FileImage {
    void (*release)(void*);
    void* instance;
    const void* buffer;
    int width, height, pitch, format;
};

using DoCall = uint64_t (*)(void*);
using ImageCall = uint64_t (*)(void*, std::shared_ptr<void>*);
using MakeTexture = void* (*)(void*, const void*);
using TextureCreate = void (*)(void*, const D3D11_TEXTURE2D_DESC*, const D3D11_SUBRESOURCE_DATA*, double);
using GetImageFile = FileImage* (*)(FileImage*, const wchar_t*);
using GetVideoFile = FileImage* (*)(FileImage*, const wchar_t*, int, int);
using GetVideoTime = FileImage* (*)(FileImage*, const wchar_t*, int, double);

Found f;
uint8_t* exe;
DoCall doCall;
MakeTexture makeTexture;
GetImageFile getImageFile;
GetVideoFile getVideoFile;
GetVideoTime getVideoTime;
std::atomic<uint64_t> formatFallbacks;

template <class T>
T& at(const void* p, int32_t offset) {
    return *reinterpret_cast<T*>(const_cast<uint8_t*>(static_cast<const uint8_t*>(p)) + offset);
}

uint64_t doCallHook(void* self) {
    void* callback = at<void*>(self, f.doCallCallback);
    auto* buffer = at<void*>(self, f.doCallRenderBuffer);
    if (!callback || !buffer) return doCall(self);
    auto& texture = at<ID3D11Texture2D*>(buffer, f.renderBufferTexture);
    if (!texture) return doCall(self);
    const bool exclusive = f.canTransferTexture && at<std::shared_ptr<void>>(self, f.doCallRenderBuffer).use_count() == 1;
    auto image = makeGpuImage(texture, f, exclusive ? &texture : nullptr);
    if (!image) return doCall(self);
    return reinterpret_cast<ImageCall>((*static_cast<void***>(callback))[2])(callback, &image);
}

void* readBack(void* rb, const GpuImage* g) {
    if (formatFallbacks++ == 0) log(L"NestedSceneBoost: GPU 画像の形式が描画の形式と違うため、CPU へ読み戻しました");
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<ID3D11Texture2D> staging;
    g->texture->GetDevice(&dev);
    dev->GetImmediateContext(&ctx);
    D3D11_TEXTURE2D_DESC d;
    g->texture->GetDesc(&d);
    d.Usage = D3D11_USAGE_STAGING;
    d.BindFlags = d.MiscFlags = 0;
    d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    GpuImage copy = *g;
    uint32_t pitch = at<uint32_t>(g->head, f.imagePitch);
    std::vector<uint8_t> pixels;
    D3D11_MAPPED_SUBRESOURCE m{};
    if (SUCCEEDED(dev->CreateTexture2D(&d, nullptr, &staging))) {
        ctx->CopyResource(staging.Get(), g->texture);
        if (SUCCEEDED(ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &m))) {
            pitch = m.RowPitch;
            pixels.assign(static_cast<uint8_t*>(m.pData), static_cast<uint8_t*>(m.pData) + size_t(pitch) * d.Height);
            ctx->Unmap(staging.Get(), 0);
        }
    }
    if (pixels.empty()) {
        log(L"NestedSceneBoost: GPU 画像を読み戻せませんでした");
        pixels.resize(size_t(pitch) * d.Height);
    }
    at<uint32_t>(copy.head, f.imagePitch) = pitch;
    at<void*>(copy.head, f.imagePixels) = pixels.data();
    at<uint32_t>(copy.head, f.imageSize) = uint32_t(pixels.size());
    return makeTexture(rb, copy.head);
}

void* makeTextureHook(void* rb, const void* image) {
    if (!image || at<void*>(image, f.imagePixels) || !isGpuImage(image)) return makeTexture(rb, image);
    auto* g = static_cast<const GpuImage*>(image);
    auto* d3d = *reinterpret_cast<uint8_t**>(exe + f.direct3DVar);
    const int format = at<int>(d3d, f.direct3DPixelFormat);
    if (at<int>(g->head, f.imageFormat) != format) return readBack(rb, g);
    memset(rb, 0, f.resourceSize);
    auto* resources = *reinterpret_cast<uint8_t**>(exe + f.resourcesVar);
    for (int i = 0; i < 4; ++i) static_cast<uint8_t**>(rb)[i] = resources + f.resourceBase[i];
    at<uint8_t*>(rb, f.resourceDirect3D) = d3d;
    const uint32_t width = at<uint32_t>(g->head, f.imageWidth), height = at<uint32_t>(g->head, f.imageHeight);
    at<uint32_t>(rb, f.resourceWidth) = width;
    at<uint32_t>(rb, f.resourceHeight) = height;
    at<int>(rb, f.resourceFormat) = format;
    const D3D11_TEXTURE2D_DESC desc{width, height, 1, 1, DXGI_FORMAT(format), {1, 0}, D3D11_USAGE_DEFAULT,
                                    D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET | D3D11_BIND_UNORDERED_ACCESS, 0, 0};
    reinterpret_cast<TextureCreate>(exe + f.textureCacheCreate)(static_cast<uint8_t*>(rb) + f.resourceTexture, &desc, nullptr, 0);
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    g->texture->GetDevice(&dev);
    dev->GetImmediateContext(&ctx);
    ctx->CopyResource(at<ID3D11Texture2D*>(rb, f.resourceTexture), g->texture);
    return rb;
}

FileImage* notCached(FileImage* r) {
    if (r->instance && !r->buffer) {
        r->release(r->instance);
        *r = {};
    }
    return r;
}

FileImage* getImageFileHook(FileImage* r, const wchar_t* file) { return notCached(getImageFile(r, file)); }
FileImage* getVideoFileHook(FileImage* r, const wchar_t* file, int track, int frame) {
    return notCached(getVideoFile(r, file, track, frame));
}
FileImage* getVideoTimeHook(FileImage* r, const wchar_t* file, int track, double time) {
    return notCached(getVideoTime(r, file, track, time));
}

template <class Fn>
bool entry(const Entry& e, Fn hook, Fn& original) {
    return detour(exe + e.rva, {Prologue{e.prologue}}, reinterpret_cast<void*>(hook), reinterpret_cast<void**>(&original));
}

}

bool installSceneHooks(const Found& found) {
    f = found;
    exe = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    return entry(f.makeTexture, &makeTextureHook, makeTexture) && entry(f.getImageFileCache, &getImageFileHook, getImageFile) &&
           entry(f.getVideoFileCache, &getVideoFileHook, getVideoFile) &&
           entry(f.getVideoFileCacheByTime, &getVideoTimeHook, getVideoTime) &&
           patchSlot(reinterpret_cast<void**>(exe + f.doCallSlot), reinterpret_cast<void*>(&doCallHook), reinterpret_cast<void**>(&doCall));
}

void logFallbacks() {
    log(L"NestedSceneBoost: テクスチャの移管 %llu 枚、返却 %llu 枚",
        (unsigned long long)transferred.load(), (unsigned long long)returned.load());
    log(L"NestedSceneBoost: GPU 画像 %llu 枚、元の処理に任せた回数 上限=%llu 作成=%llu 形式=%llu", (unsigned long long)gpuImages.load(),
        (unsigned long long)budgetFallbacks.load(), (unsigned long long)createFallbacks.load(), (unsigned long long)formatFallbacks.load());
}

}
