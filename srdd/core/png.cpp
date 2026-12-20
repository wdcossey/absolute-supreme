#include "png.hpp"

#include <windows.h>

#include <cstdio>
#include <cstring>

namespace srdd {

uint32_t crc32(const uint8_t* data, size_t size, uint32_t crc) {
  static uint32_t table[256];
  static bool ready = false;
  if (!ready) {
    for (uint32_t n = 0; n < 256; ++n) {
      uint32_t c = n;
      for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xedb88320u ^ (c >> 1) : c >> 1;
      table[n] = c;
    }
    ready = true;
  }
  crc = ~crc;
  for (size_t i = 0; i < size; ++i) crc = table[(crc ^ data[i]) & 0xff] ^ (crc >> 8);
  return ~crc;
}

uint32_t adler32(const uint8_t* data, size_t size, uint32_t adler) {
  uint32_t a = adler & 0xffff, b = adler >> 16;
  for (size_t i = 0; i < size; ++i) {
    a = (a + data[i]) % 65521;
    b = (b + a) % 65521;
  }
  return b << 16 | a;
}

namespace {

void put32(std::vector<uint8_t>& out, uint32_t v) {
  out.insert(out.end(), {static_cast<uint8_t>(v >> 24), static_cast<uint8_t>(v >> 16), static_cast<uint8_t>(v >> 8),
                         static_cast<uint8_t>(v)});
}

void chunk(std::vector<uint8_t>& out, const char type[4], const uint8_t* data, size_t size) {
  put32(out, static_cast<uint32_t>(size));
  const size_t start = out.size();
  out.insert(out.end(), type, type + 4);
  if (size) out.insert(out.end(), data, data + size);
  put32(out, crc32(out.data() + start, size + 4));
}

}  // namespace

void encodePng(const uint32_t* rgba, uint32_t width, uint32_t height, std::vector<uint8_t>& out) {
  out.clear();
  static const uint8_t kSignature[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
  out.insert(out.end(), kSignature, kSignature + 8);
  uint8_t header[13] = {};
  for (int i = 0; i < 4; ++i) {
    header[i] = static_cast<uint8_t>(width >> (24 - 8 * i));
    header[4 + i] = static_cast<uint8_t>(height >> (24 - 8 * i));
  }
  header[8] = 8;  // bits per channel
  header[9] = 2;  // RGB
  chunk(out, "IHDR", header, sizeof(header));

  // The image data: each row is filter byte 0 and RGB.
  const size_t rowBytes = 1 + static_cast<size_t>(width) * 3;
  std::vector<uint8_t> raw(rowBytes * height);
  for (uint32_t y = 0; y < height; ++y) {
    uint8_t* row = raw.data() + y * rowBytes;
    row[0] = 0;
    for (uint32_t x = 0; x < width; ++x) {
      const uint32_t p = rgba[static_cast<size_t>(y) * width + x];
      row[1 + x * 3] = static_cast<uint8_t>(p);
      row[2 + x * 3] = static_cast<uint8_t>(p >> 8);
      row[3 + x * 3] = static_cast<uint8_t>(p >> 16);
    }
  }
  // zlib: header (deflate, 32K window, no preset dictionary, fastest), stored blocks of up to 65535
  // bytes (BFINAL on the last), then Adler-32 of the raw data.
  std::vector<uint8_t> z = {0x78, 0x01};
  z.reserve(raw.size() + raw.size() / 65535 * 5 + 16);
  size_t offset = 0;
  do {
    const size_t n = std::min<size_t>(65535, raw.size() - offset);
    const bool last = offset + n == raw.size();
    z.push_back(last ? 1 : 0);
    z.insert(z.end(), {static_cast<uint8_t>(n), static_cast<uint8_t>(n >> 8), static_cast<uint8_t>(~n), static_cast<uint8_t>(~n >> 8)});
    z.insert(z.end(), raw.begin() + static_cast<ptrdiff_t>(offset), raw.begin() + static_cast<ptrdiff_t>(offset + n));
    offset += n;
  } while (offset < raw.size());
  put32(z, adler32(raw.data(), raw.size()));
  chunk(out, "IDAT", z.data(), z.size());
  chunk(out, "IEND", nullptr, 0);
}

std::wstring saveScreenshot(const uint32_t* rgba, uint32_t width, uint32_t height) {
  wchar_t dir[MAX_PATH] = {};
  const DWORD n = GetModuleFileNameW(nullptr, dir, MAX_PATH);
  wchar_t* slash = n ? wcsrchr(dir, L'\\') : nullptr;
  if (!slash) return std::wstring();
  wcscpy_s(slash + 1, MAX_PATH - (slash + 1 - dir), L"screenshots");
  CreateDirectoryW(dir, nullptr);
  SYSTEMTIME t;
  GetLocalTime(&t);
  wchar_t path[MAX_PATH] = {};
  for (int i = 0; i < 100; ++i) {
    wchar_t suffix[8] = {};
    if (i) swprintf_s(suffix, L"_%d", i);
    swprintf_s(path, L"%s\\supreme_%04u%02u%02u_%02u%02u%02u%s.png", dir, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute,
               t.wSecond, suffix);
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) break;
  }
  std::vector<uint8_t> png;
  encodePng(rgba, width, height, png);
  HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (f == INVALID_HANDLE_VALUE) return std::wstring();
  DWORD written = 0;
  const bool ok = WriteFile(f, png.data(), static_cast<DWORD>(png.size()), &written, nullptr) && written == png.size();
  CloseHandle(f);
  if (!ok) {
    DeleteFileW(path);
    return std::wstring();
  }
  return path;
}

}  // namespace srdd
