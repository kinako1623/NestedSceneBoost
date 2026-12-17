#pragma once
#include <cstdint>
#include <windows.h>
#include "logger2.h"

namespace nsb {
extern LOG_HANDLE* logger;
void log(const wchar_t* fmt, ...);
}
