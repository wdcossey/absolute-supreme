// srDD_<name>.log (srDD_Vulkan.log), next to the DLL. Opened on the first line, truncated once per process.
#pragma once

namespace srdd::log {

void line(const char* format, ...);
// From DllMain at process exit: other threads are gone, maybe holding the log lock, so lines are
// written only if the lock is free.
void setExiting();
// The DLL's own folder, with a trailing backslash (for the log and anything else next to it).
const wchar_t* moduleDir();

}  // namespace srdd::log

#define VLOG(...) ::srdd::log::line(__VA_ARGS__)
