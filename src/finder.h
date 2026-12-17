#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "pe.h"

namespace nsb {

struct Entry {
    uint32_t rva = 0;
    std::vector<uint8_t> prologue;
};

struct Found {
    uint32_t inputVideo = 0, renderingTargetObject = 0, prefetch = 0, renderScene = 0, doCall = 0, doCallSlot = 0;
    uint32_t cacheLookup = 0, fillTexture = 0, textureCacheCreate = 0, readImage = 0;
    Entry makeTexture, getImageFileCache, getVideoFileCache, getVideoFileCacheByTime;
    int32_t renderBufferTexture = 0, doCallCallback = 0, doCallRenderBuffer = 0;
    bool canTransferTexture = false;
    int32_t imageWidth = 0, imageHeight = 0, imagePitch = 0, imageFormat = 0, imagePixels = 0, imageSize = 0;
    uint32_t resourcesVar = 0, direct3DVar = 0;
    int32_t resourceBase[4] = {};
    int32_t resourceDirect3D = 0, direct3DPixelFormat = 0, resourceWidth = 0, resourceHeight = 0, resourceFormat = 0;
    int32_t resourceTexture = 0, resourceSize = 0;
};

struct Step {
    std::wstring name;
    bool ok;
    std::wstring detail;
};

std::optional<Found> findScene(const Image& img, std::vector<Step>& steps);

}
