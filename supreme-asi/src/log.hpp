#pragma once
#include <string>

namespace supreme::log {

void init(const std::wstring& path, bool enabled);
bool enabled();
void write(const char* fmt, ...);

}  // namespace supreme::log

#define SLOG(...) do { if (::supreme::log::enabled()) ::supreme::log::write(__VA_ARGS__); } while (0)
