#include "hook.h"

#include <windows.h>

#include <cstring>

namespace nsb {

bool patchSlot(void** slot, void* replacement, void** original) {
    DWORD old;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) return false;
    if (original) *original = *slot;
    *slot = replacement;
    DWORD ignored;
    VirtualProtect(slot, sizeof(void*), old, &ignored);
    return true;
}

static uint8_t* allocNear(uintptr_t target, size_t size) {
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    const uintptr_t g = si.dwAllocationGranularity, span = 0x7FFF0000;
    for (uintptr_t d = g; d < span; d += g) {
        for (int sign = -1; sign <= 1; sign += 2) {
            uintptr_t a = sign < 0 ? target - d : target + d;
            if (sign < 0 ? a >= target : a < target) continue;
            a &= ~(g - 1);
            if (void* p = VirtualAlloc((void*)a, size, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE)) return (uint8_t*)p;
        }
    }
    return nullptr;
}

bool detour(void* target, const std::vector<Prologue>& known, void* replacement, void** trampoline) {
    auto* t = (uint8_t*)target;
    const Prologue* hit = nullptr;
    for (auto& k : known)
        if (k.bytes.size() >= 5 && memcmp(t, k.bytes.data(), k.bytes.size()) == 0) { hit = &k; break; }
    if (!hit) return false;
    const size_t n = hit->bytes.size();
    uint8_t* tr = allocNear((uintptr_t)t, n + 28);
    if (!tr) return false;
    memcpy(tr, hit->bytes.data(), n);
    const uint8_t jmp[6] = {0xFF, 0x25, 0, 0, 0, 0};
    memcpy(tr + n, jmp, 6);
    uintptr_t back = (uintptr_t)t + n;
    memcpy(tr + n + 6, &back, 8);
    memcpy(tr + n + 14, jmp, 6);
    memcpy(tr + n + 20, &replacement, 8);

    DWORD old;
    if (!VirtualProtect(t, 5, PAGE_EXECUTE_READWRITE, &old)) { VirtualFree(tr, 0, MEM_RELEASE); return false; }
    int32_t rel = (int32_t)((intptr_t)(tr + n + 14) - (intptr_t)(t + 5));
    t[0] = 0xE9;
    memcpy(t + 1, &rel, 4);
    DWORD ignored;
    VirtualProtect(t, 5, old, &ignored);
    FlushInstructionCache(GetCurrentProcess(), t, 5);
    *trampoline = tr;
    return true;
}

}
