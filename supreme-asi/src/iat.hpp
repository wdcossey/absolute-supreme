#pragma once
#include <windows.h>

namespace supreme {

// Replaces one entry in a module's import address table.
// Returns the previous function pointer, or nullptr if the import was not found.
void* patchImport(HMODULE module, const char* importDll, const char* function, void* replacement);

// Replaces every import of `function`, whichever DLL it is imported from (useful when
// a system DLL imports through API sets such as api-ms-win-core-file-l1-1-0.dll).
// Returns the number of entries patched.
int patchImportAnyDll(HMODULE module, const char* function, void* replacement);

}  // namespace supreme
