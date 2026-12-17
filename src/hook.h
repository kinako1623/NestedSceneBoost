#pragma once
#include <cstdint>
#include <vector>

namespace nsb {

struct Prologue { std::vector<uint8_t> bytes; };

bool patchSlot(void** slot, void* replacement, void** original);
bool detour(void* target, const std::vector<Prologue>& known, void* replacement, void** trampoline);

}
