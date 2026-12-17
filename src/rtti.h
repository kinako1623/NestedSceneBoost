#pragma once
#include <cstdint>
#include <optional>
#include <string_view>

#include "pe.h"

namespace nsb {

std::optional<uint32_t> vftableOf(const Image& img, std::string_view rttiName);

}
