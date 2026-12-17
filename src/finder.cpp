#include "finder.h"

#include <windows.h>

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string_view>

#include "cache2.h"
#include "pattern.h"
#include "rtti.h"

namespace nsb {

namespace {

constexpr const wchar_t* kSceneVftable = L"scene_vftable";
constexpr const wchar_t* kScenePrefetch = L"scene_prefetch";
constexpr const wchar_t* kPrefetchRender = L"prefetch_render";
constexpr const wchar_t* kRenderCallback = L"render_callback";
constexpr const wchar_t* kDoCall = L"do_call";
constexpr const wchar_t* kReadImage = L"read_image";
constexpr const wchar_t* kInputVideo = L"input_video";
constexpr const wchar_t* kCacheLookup = L"cache_lookup";
constexpr const wchar_t* kMakeTexture = L"make_texture";
constexpr const wchar_t* kFillTexture = L"fill_texture";
constexpr const wchar_t* kTextureCreate = L"texture_create";
constexpr const wchar_t* kCacheTable = L"cache_api_table";
constexpr const wchar_t* kCacheImageFile = L"cache_api_image_file";
constexpr const wchar_t* kCacheVideoFile = L"cache_api_video_file";
constexpr const wchar_t* kCacheVideoTime = L"cache_api_video_time";

std::wstring hex(int64_t v) {
    wchar_t b[24];
    swprintf(b, 24, v < 0 ? L"-0x%llx" : L"0x%llx", (unsigned long long)(v < 0 ? -v : v));
    return b;
}

std::wstring wide(std::string_view s) { return {s.begin(), s.end()}; }

struct Finder {
    const Image& img;
    Captures c;
    std::wstring why;

    bool fail(std::wstring w) { why = std::move(w); return false; }

    int64_t operator[](const char* k) const {
        auto it = c.find(k);
        return it == c.end() ? 0 : it->second;
    }


    const RUNTIME_FUNCTION* fn(int64_t rva) const {
        auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(img.at(0));
        auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(img.at(dos->e_lfanew));
        auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
        auto f = reinterpret_cast<const RUNTIME_FUNCTION*>(img.at(dir.VirtualAddress));
        if (!f || rva < 0 || rva >= img.size()) return nullptr;
        auto e = f + dir.Size / sizeof(RUNTIME_FUNCTION);
        auto it = std::lower_bound(f, e, uint32_t(rva), [](const RUNTIME_FUNCTION& r, uint32_t v) { return r.BeginAddress < v; });
        return it != e && it->BeginAddress == rva ? it : nullptr;
    }

    bool isFn(const char* name) { return fn((*this)[name]) || fail(wide(name) + L" が関数の先頭ではない"); }

    bool add(const char* k, int64_t v) {
        if (v < 0) return fail(wide(k) + L" の位置が先頭より前です");
        auto [it, fresh] = c.emplace(k, v);
        return fresh || it->second == v || fail(wide(k) + L" が別の段と食い違う: " + hex(v) + L" と " + hex(it->second));
    }

    bool once(uint32_t from, uint32_t to, const char* s, uint32_t& at, int i) {
        auto p = Pattern::parse(s);
        auto hits = scan(img, {img.at(from), to - from}, p);
        if (hits.size() != 1) return fail(L"パターン " + std::to_wstring(i) + L" の一致が " + std::to_wstring(hits.size()) + L" 件");
        at = hits[0];
        auto m = match(img, at, p);
        for (auto& [k, v] : *m)
            if (!add(k.c_str(), v)) return false;
        return true;
    }

    bool calls(uint32_t from, uint32_t to, int expected) {
        auto t = img.section(".text");
        int64_t tb = img.rva(t.data()), te = tb + int64_t(t.size());
        int n = 0;
        for (uint32_t i = from; i < to; ++i) {
            const uint8_t* p = img.at(i);
            if (p[0] == 0xE8 && i + 5 <= to) {
                int32_t d;
                memcpy(&d, p + 1, 4);
                int64_t g = int64_t(i) + 5 + d;
                if (g >= tb && g < te && (fn(g) || g % 16 == 0)) ++n, i += 4;
            } else if (p[0] == 0xFF && i + 1 < to && (p[1] & 0x38) == 0x10) {
                ++n;
            }
        }
        return n == expected || fail(L"呼び出しは " + std::to_wstring(n) + L" 件です。対応ビルドでは " + std::to_wstring(expected) + L" 件です");
    }

    bool inOrder(int64_t f, int expected, std::initializer_list<const char*> pats) {
        auto r = fn(f);
        if (!r) return fail(hex(f) + L" が関数の先頭ではない");
        uint32_t prev = 0, at = 0;
        int i = 0;
        for (auto s : pats) {
            if (!once(r->BeginAddress, r->EndAddress, s, at, ++i)) return false;
            if (at < prev) return fail(L"パターン " + std::to_wstring(i) + L" の順が違う");
            prev = at;
        }
        return calls(r->BeginAddress, r->EndAddress, expected);
    }

    static size_t insnLen(const uint8_t* p) {
        if ((p[0] & 0xF8) == 0x50) return 1;
        if ((p[0] == 0x40 || p[0] == 0x41) && (p[1] & 0xF8) == 0x50) return 2;
        if ((p[0] == 0x48 || p[0] == 0x4C) && p[1] == 0x89 && (p[2] & 0xC7) == 0x44 && p[3] == 0x24) return 5;
        if (p[0] == 0x48 && p[1] == 0x8D && p[2] == 0x6C && p[3] == 0x24) return 5;
        if (p[0] == 0x48 && p[1] == 0x83 && p[2] == 0xEC) return 4;
        if (p[0] == 0x48 && p[1] == 0x81 && p[2] == 0xEC) return 7;
        return 0;
    }

    bool entry(const char* name, Entry& e) {
        e.rva = uint32_t((*this)[name]);
        if (!fn(e.rva)) return fail(wide(name) + L" が関数の先頭ではない");
        const uint8_t* p = img.at(e.rva);
        size_t n = 0;
        while (n < 5) {
            size_t len = insnLen(p + n);
            if (!len) return fail(wide(name) + L" の先頭の命令が登録に無い: +" + std::to_wstring(n));
            n += len;
        }
        e.prologue.assign(p, p + n);
        return true;
    }

    bool slot(uint32_t vft, int i, const char* name) {
        auto p = img.at(vft + 8 * i);
        uint64_t v;
        if (!p) return fail(L"仮想関数表の枠 " + std::to_wstring(i) + L" が範囲外");
        memcpy(&v, p, 8);
        return add(name, img.rvaOfVa(v)) && isFn(name);
    }

    bool typeName(uint32_t vft, std::string_view prefix, std::string_view suffix) {
        auto p = img.at(vft - 8);
        uint64_t v;
        if (!p) return fail(L"仮想関数表の前に型情報が無い");
        memcpy(&v, p, 8);
        auto col = img.at(img.rvaOfVa(v));
        uint32_t sig, td;
        if (!col) return fail(L"型情報が範囲外");
        memcpy(&sig, col, 4);
        memcpy(&td, col + 12, 4);
        auto name = img.at(td + 16);
        if (sig != 1 || !name) return fail(L"型情報の形が違う");
        std::string_view s(reinterpret_cast<const char*>(name), strnlen(reinterpret_cast<const char*>(name), img.size() - td - 16));
        if (!s.starts_with(prefix) || !s.ends_with(suffix)) return fail(L"型の名前が違う: " + wide(s));
        return true;
    }

    std::vector<uint32_t> leaRefs(uint32_t target) {
        std::vector<uint32_t> r;
        auto t = img.section(".text");
        uint32_t base = img.rva(t.data());
        for (size_t i = 0; i + 7 <= t.size(); ++i) {
            if ((t[i] != 0x48 && t[i] != 0x4C) || t[i + 1] != 0x8D || (t[i + 2] & 0xC7) != 0x05) continue;
            int32_t d;
            memcpy(&d, &t[i + 3], 4);
            if (base + i + 7 + int64_t(d) == target) r.push_back(base + uint32_t(i));
        }
        return r;
    }

    std::optional<uint32_t> stringRef(std::string_view s) {
        std::string needle(1, '\0');
        needle.append(s).push_back('\0');
        auto rd = img.section(".rdata");
        auto it = std::search(rd.begin(), rd.end(), needle.begin(), needle.end());
        if (it == rd.end()) return fail(L"文字列が無い: " + wide(s)), std::nullopt;
        auto refs = leaRefs(img.rva(&*it) + 1);
        if (refs.size() != 1) return fail(L"文字列の参照が " + std::to_wstring(refs.size()) + L" 件: " + wide(s)), std::nullopt;
        return refs[0];
    }

    bool cacheTable() {
        auto get = stringRef("InitializeCache");
        if (!get) return false;
        uint32_t at = 0, end = *get + 0x400;
        char pat[200];
        snprintf(pat, sizeof pat,
                 "48 8D 05 {getImageFileCache:rel32} ?? 89 ?? %02zX 48 8D 05 {getVideoFileCache:rel32} ?? 89 ?? %02zX "
                 "48 8D 05 {getVideoFileCacheByTime:rel32} ?? 89 ?? %02zX",
                 offsetof(CACHE_HANDLE, get_image_file_cache), offsetof(CACHE_HANDLE, get_video_file_cache),
                 offsetof(CACHE_HANDLE, get_video_file_cache_by_time));
        if (!once(*get, end, pat, at, 1)) return false;
        auto proc = stringRef("(void (*)(CACHE_HANDLE*))initializeCacheProc");
        if (!proc) return false;
        if (*proc < at || *proc >= end) return fail(L"initializeCacheProc の参照が表の後に無い");
        return calls(*get, *proc, 6) && isFn("getImageFileCache") && isFn("getVideoFileCache") && isFn("getVideoFileCacheByTime");
    }
};

}

std::optional<Found> findScene(const Image& img, std::vector<Step>& steps) {
    Finder x{img};
    Found f;
    auto step = [&](const wchar_t* name, bool ok, auto detail) {
        steps.push_back({name, ok, ok ? detail() : x.why});
        return ok;
    };

    auto vft = vftableOf(img, ".?AVSceneLoad@Effect@@");
    bool ok = vft ? x.slot(*vft, 1, "inputVideo") && x.slot(*vft, 2, "renderingTargetObject")
                  : x.fail(L"RTTI に .?AVSceneLoad@Effect@@ が無い");
    if (!step(kSceneVftable, ok, [&] { return L"inputVideo=" + hex(x["inputVideo"]) + L" renderingTargetObject=" + hex(x["renderingTargetObject"]); }))
        return std::nullopt;

    ok = x.inOrder(x["renderingTargetObject"], 5, {"FF 50 18 84 C0 74", "48 8D 8F {imageCache:disp32} E8 {prefetch:rel32}"}) && x.isFn("prefetch");
    if (!step(kScenePrefetch, ok, [&] { return L"prefetch=" + hex(x["prefetch"]); })) return std::nullopt;

    ok = x.inOrder(x["prefetch"], 17, {"66 83 38 2A 0F 85", "E8 {cacheGet:rel32} 4C 8B 20", "48 8B D6 48 8B CB E8 {renderScene:rel32}"}) &&
         x.isFn("cacheGet") && x.isFn("renderScene");
    if (!step(kPrefetchRender, ok, [&] { return L"renderScene=" + hex(x["renderScene"]); })) return std::nullopt;

    ok = x.inOrder(x["renderScene"], 16, {"E8 ?? ?? ?? ?? 48 8B D8 48 8D 05 {callbackVftable:rel32} 48 89 03"}) &&
         x.typeName(uint32_t(x["callbackVftable"]), ".?AV?$_Func_impl_no_alloc@V<lambda_", "@@X$$V@std@@") &&
         x.slot(uint32_t(x["callbackVftable"]), 2, "doCall");
    if (!step(kRenderCallback, ok, [&] { return L"_Do_call=" + hex(x["doCall"]) + L" 枠=" + hex(x["callbackVftable"] + 16); }))
        return std::nullopt;

    ok = x.inOrder(x["doCall"], 5, {"48 8B 49 {renderBuffer:disp8} E8 {readImage:rel32} 48 8B F8",
                                 "48 8B 4B {callback:disp8} 48 85 C9 74 ?? 48 8B 01 48 8B D7 FF 50 10"}) &&
         x.isFn("readImage");
    if (!step(kDoCall, ok, [&] {
            return L"readImage=" + hex(x["readImage"]) + L" field_40=" + hex(x["callback"]) + L" field_48=" + hex(x["renderBuffer"]);
        }))
        return std::nullopt;

    ok = x.inOrder(x["readImage"], 9, {"4D 8B 46 {renderBufferTexture:disp8} 48 8B 54 24 ?? FF 90 78 01 00 00"});
    if (!step(kReadImage, ok, [&] { return L"RenderBuffer.texture=" + hex(x["renderBufferTexture"]); })) return std::nullopt;

    ok = x.inOrder(x["inputVideo"], 12, {"48 8D 8F {imageCache:disp32} E8 {cacheLookup:rel32}",
                                     "48 8B D5 48 8B C8 C5 F8 77 E8 {makeTexture:rel32} 49 89 06"}) &&
         x.isFn("cacheLookup");
    if (!step(kInputVideo, ok, [&] { return L"cacheLookup=" + hex(x["cacheLookup"]) + L" makeTexture=" + hex(x["makeTexture"]); }))
        return std::nullopt;

    ok = x.inOrder(x["cacheLookup"], 12, {"66 83 38 2A 75", "48 8B D6 E8 {cacheGet:rel32} E9"});
    if (!step(kCacheLookup, ok, [&] { return L"cacheGet=" + hex(x["cacheGet"]); })) return std::nullopt;

    ok = x.entry("makeTexture", f.makeTexture) &&
         x.inOrder(x["makeTexture"], 10,
                   {"48 8B 05 {resources:rel32} 4C 8D 88 {res0:disp32} 4C 89 09 4C 8D 90 {res1:disp32} 4C 89 51 08 "
                    "4C 8D 98 {res2:disp32} 4C 89 59 10 48 8D B8 {res3:disp32} 48 89 79 18 4C 8B 05 {direct3D:rel32} "
                    "4C 89 41 {rbDirect3D:disp8} 45 33 F6 4C 89 71 {rbWidth:disp8} 41 8B 80 {pixelFormat:disp32} 89 41 {rbFormat:disp8} "
                    "4C 89 71 {rbTexture:disp8} C5 F9 EF C0 33 C0 C5 FC 11 41 40 48 89 41 60 89 41 68 4C 89 71 70 4C 89 71 78 "
                    "4C 89 B1 {rbLast:disp32} 8B 49 {rbFormatCmp:disp8} 39 4A {imageFormat:disp8} 75 ?? 48 8B CB C5 F8 77 E8 {fillTexture:rel32}"}) &&
          x.isFn("fillTexture") && (x["rbFormatCmp"] == x["rbFormat"] || x.fail(L"比べる format の位置が書く位置と違う")) &&
          ((x["rbTexture"] + 8 == 0x40 && x["rbLast"] == 0x78 + 8) || x.fail(L"ResourceBuffer の初期化位置が連続しません"));
    if (!step(kMakeTexture, ok, [&] {
            return L"fillTexture=" + hex(x["fillTexture"]) + L" 先頭=" + std::to_wstring(f.makeTexture.prologue.size()) +
                   L"バイト ResourceBuffer.size=" + hex(x["rbLast"] + 8);
        }))
        return std::nullopt;

    ok = x.inOrder(x["fillTexture"], 3,
                   {"8B 02 48 8B D9 89 41 {rbWidth:disp8} 8B 42 {imageHeight:disp8} 89 41 {rbHeight:disp8} 8B 42 {imageFormat:disp8} "
                    "83 F8 6B 89 41 {rbFormat:disp8} B9 45 00 00 00 0F 44 C1 48 8B CB 89 43 {rbFormatFinal:disp8} 48 8B 42 {imagePixels:disp8} "
                    "48 89 44 24 ?? 8B 42 {imagePitch:disp8} 89 44 24 ?? 8B 42 {imageSize:disp8} 89 44 24 ?? E8",
                    "48 8D 4B {rbTexture:disp8} 4C 8D 44 24 ?? 48 8D 54 24 ?? E8 {textureCacheCreate:rel32}"}) &&
         x.isFn("textureCacheCreate") && (x["rbFormatFinal"] == x["rbFormat"] || x.fail(L"形式の書き込み位置が一致しません"));
    if (!step(kFillTexture, ok, [&] {
            return L"Media_TextureCache_Create=" + hex(x["textureCacheCreate"]) + L" ImageBuffer: height=" + hex(x["imageHeight"]) +
                   L" pitch=" + hex(x["imagePitch"]) + L" format=" + hex(x["imageFormat"]) + L" pixels=" + hex(x["imagePixels"]) +
                   L" field_1c=" + hex(x["imageSize"]) + L" ResourceBuffer.texture=" + hex(x["rbTexture"]);
        }))
        return std::nullopt;

    ok = x.inOrder(x["textureCacheCreate"], 12, {"48 83 39 00 74 05 E8 ?? ?? ?? ?? 4C 8D 43 08"});
    if (!step(kTextureCreate, ok, [] { return std::wstring(); })) return std::nullopt;

    ok = x.cacheTable();
    if (!step(kCacheTable, ok, [&] {
            return L"get_image_file_cache=" + hex(x["getImageFileCache"]) + L" get_video_file_cache=" + hex(x["getVideoFileCache"]) +
                   L" get_video_file_cache_by_time=" + hex(x["getVideoFileCacheByTime"]);
        }))
        return std::nullopt;

    ok = x.entry("getImageFileCache", f.getImageFileCache) &&
         x.inOrder(x["getImageFileCache"], 12, {"49 81 C6 {imageCache:disp32}", "49 8D 4E 68 E8 {cacheGet:rel32}"});
    if (!step(kCacheImageFile, ok, [&] { return L"先頭=" + std::to_wstring(f.getImageFileCache.prologue.size()) + L"バイト"; })) return std::nullopt;

    ok = x.entry("getVideoFileCache", f.getVideoFileCache) &&
         x.inOrder(x["getVideoFileCache"], 10, {"49 8D 8E {imageCache:disp32} E8 {videoCacheGet:rel32}"}) && x.isFn("videoCacheGet");
    if (!step(kCacheVideoFile, ok, [&] { return L"先頭=" + std::to_wstring(f.getVideoFileCache.prologue.size()) + L"バイト"; })) return std::nullopt;

    ok = x.entry("getVideoFileCacheByTime", f.getVideoFileCacheByTime) &&
         x.inOrder(x["getVideoFileCacheByTime"], 10, {"48 8D 8D {imageCache:disp32} E8 {cacheLookup:rel32}"});
    if (!step(kCacheVideoTime, ok, [&] { return L"先頭=" + std::to_wstring(f.getVideoFileCacheByTime.prologue.size()) + L"バイト"; })) return std::nullopt;

    auto r = [&](const char* k) { return uint32_t(x[k]); };
    auto o = [&](const char* k) { return int32_t(x[k]); };
    f.inputVideo = r("inputVideo");
    f.renderingTargetObject = r("renderingTargetObject");
    f.prefetch = r("prefetch");
    f.renderScene = r("renderScene");
    f.doCall = r("doCall");
    f.doCallSlot = r("callbackVftable") + 16;
    f.cacheLookup = r("cacheLookup");
    f.fillTexture = r("fillTexture");
    f.textureCacheCreate = r("textureCacheCreate");
    f.readImage = r("readImage");
    f.renderBufferTexture = o("renderBufferTexture");
    f.doCallCallback = o("callback");
    f.doCallRenderBuffer = o("renderBuffer");
    uint32_t at = 0;
    auto render = x.fn(f.renderScene);
    f.canTransferTexture = render && x.once(render->BeginAddress, render->EndAddress,
        "48 8B 45 A0 48 89 43 {renderBuffer:disp8} 48 8B 45 A8 48 89 43 {renderControl:disp8} C5 F9 EF C0 C5 FA 7F 45 A0",
        at, 1) && x["renderControl"] == f.doCallRenderBuffer + 8;
    f.imageWidth = 0;
    f.imageHeight = o("imageHeight");
    f.imagePitch = o("imagePitch");
    f.imageFormat = o("imageFormat");
    f.imagePixels = o("imagePixels");
    f.imageSize = o("imageSize");
    f.resourcesVar = r("resources");
    f.direct3DVar = r("direct3D");
    f.resourceBase[0] = o("res0");
    f.resourceBase[1] = o("res1");
    f.resourceBase[2] = o("res2");
    f.resourceBase[3] = o("res3");
    f.resourceDirect3D = o("rbDirect3D");
    f.direct3DPixelFormat = o("pixelFormat");
    f.resourceWidth = o("rbWidth");
    f.resourceHeight = o("rbHeight");
    f.resourceFormat = o("rbFormat");
    f.resourceTexture = o("rbTexture");
    f.resourceSize = o("rbLast") + 8;
    auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(img.at(0));
    auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(img.at(dos->e_lfanew));
    const auto timestamp = nt->FileHeader.TimeDateStamp;
    const wchar_t* version = L"未確認のビルド。フック対象と関連構造の検査に合格";
    if (img.size() == 0x5fc000 && timestamp == 0x6aee6718) version = L"AviUtl2 2.1.17";
    if (img.size() == 0x62e000 && timestamp == 0x6b1c9af1) version = L"AviUtl2 2.1.22";
    steps.push_back({L"host_build", true, version});
    return f;
}

}
