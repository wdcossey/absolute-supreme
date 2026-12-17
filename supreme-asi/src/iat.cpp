#include "iat.hpp"

namespace supreme {
namespace {

template <typename Visit>
void forEachImport(HMODULE module, Visit visit) {
  auto* base = reinterpret_cast<BYTE*>(module);
  auto* dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
  auto* nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
  const IMAGE_DATA_DIRECTORY& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
  if (!dir.VirtualAddress) return;

  for (auto* imp = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); imp->Name; ++imp) {
    const char* dll = reinterpret_cast<char*>(base + imp->Name);
    auto* names = reinterpret_cast<IMAGE_THUNK_DATA*>(
        base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
    auto* addresses = reinterpret_cast<IMAGE_THUNK_DATA*>(base + imp->FirstThunk);
    for (; names->u1.AddressOfData; ++names, ++addresses) {
      if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
      auto* byName = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData);
      if (!visit(dll, reinterpret_cast<char*>(byName->Name), addresses)) return;
    }
  }
}

void* write(IMAGE_THUNK_DATA* slot, void* replacement) {
  void* previous = reinterpret_cast<void*>(slot->u1.Function);
  DWORD oldProtect = 0;
  VirtualProtect(&slot->u1.Function, sizeof(void*), PAGE_READWRITE, &oldProtect);
  slot->u1.Function = reinterpret_cast<ULONG_PTR>(replacement);
  VirtualProtect(&slot->u1.Function, sizeof(void*), oldProtect, &oldProtect);
  return previous;
}

}  // namespace

void* patchImport(HMODULE module, const char* importDll, const char* function, void* replacement) {
  void* previous = nullptr;
  forEachImport(module, [&](const char* dll, const char* name, IMAGE_THUNK_DATA* slot) {
    if (_stricmp(dll, importDll) != 0 || strcmp(name, function) != 0) return true;
    previous = write(slot, replacement);
    return false;
  });
  return previous;
}

int patchImportAnyDll(HMODULE module, const char* function, void* replacement) {
  int count = 0;
  forEachImport(module, [&](const char*, const char* name, IMAGE_THUNK_DATA* slot) {
    if (strcmp(name, function) == 0) {
      write(slot, replacement);
      ++count;
    }
    return true;
  });
  return count;
}

}  // namespace supreme
