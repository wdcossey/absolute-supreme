// A minimal PNG encoder for screenshots: 8-bit RGB, no filtering, zlib "stored" (uncompressed)
// deflate blocks, CRC-32 and Adler-32 computed here. No dependencies; files are about width x height x 3
// bytes.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace srdd {

// rgba: width x height pixels, R in the low byte, top row first. Alpha is dropped.
void encodePng(const uint32_t* rgba, uint32_t width, uint32_t height, std::vector<uint8_t>& out);

uint32_t crc32(const uint8_t* data, size_t size, uint32_t crc = 0);
uint32_t adler32(const uint8_t* data, size_t size, uint32_t adler = 1);

// Writes a screenshot to <exe folder>\screenshots\supreme_YYYYMMDD_HHMMSS[_n].png; the path, or empty.
std::wstring saveScreenshot(const uint32_t* rgba, uint32_t width, uint32_t height);

}  // namespace srdd
