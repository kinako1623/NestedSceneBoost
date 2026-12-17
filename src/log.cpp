#include "log.h"
#include <cstdarg>
#include <cwchar>

namespace nsb {
LOG_HANDLE* logger;

void log(const wchar_t* fmt, ...) {
	if (!logger) return;
	wchar_t buf[1024];
	va_list args;
	va_start(args, fmt);
	vswprintf(buf, 1024, fmt, args);
	va_end(args);
	logger->info(logger, buf);
}
}
