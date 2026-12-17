#pragma once
#include <windows.h>

namespace supreme {

// Replaces one entry in a module's import address table.
// Returns the previous function pointer, or nullptr if the import was not found.
void* patchImport(HMODULE module, const char* importDll, const char* function, void* replacement);

}  // namespace supreme
