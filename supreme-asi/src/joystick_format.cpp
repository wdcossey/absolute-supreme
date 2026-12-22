#include "joystick_format.hpp"

#include <algorithm>
#include <numeric>

namespace supreme::joystick {
namespace {

// DIDFT_OPTIONAL and DIDOI_ASPECTPOSITION as literals: dinput.h may guard them by DIRECTINPUT_VERSION.
constexpr DWORD kOptional = 0x80000000;
constexpr DWORD kAspectPosition = 0x00000100;
constexpr DWORD kAxis = kOptional | DIDFT_ANYINSTANCE | DIDFT_AXIS;
constexpr DWORD kPov = kOptional | DIDFT_ANYINSTANCE | DIDFT_POV;
constexpr DWORD kButton = kOptional | DIDFT_ANYINSTANCE | DIDFT_BUTTON;

constexpr DWORD typeBits(DWORD id) { return id & 0xff; }                // DIDFT_GETTYPE
constexpr DWORD instanceOf(DWORD id) { return (id >> 8) & 0xffff; }     // DIDFT_GETINSTANCE
constexpr DWORD kAnyInstance = 0xffff;

}  // namespace

const DIDATAFORMAT& standardFormat() {
  static DIOBJECTDATAFORMAT objects[44];
  static DIDATAFORMAT format;
  if (format.dwSize == 0) {
    const GUID* const axes[8] = {&GUID_XAxis, &GUID_YAxis,  &GUID_ZAxis,  &GUID_RxAxis,
                                 &GUID_RyAxis, &GUID_RzAxis, &GUID_Slider, &GUID_Slider};
    int n = 0;
    for (int i = 0; i < 8; ++i) objects[n++] = {axes[i], static_cast<DWORD>(i * 4), kAxis, kAspectPosition};
    for (int i = 0; i < 4; ++i) objects[n++] = {&GUID_POV, static_cast<DWORD>(0x20 + i * 4), kPov, 0};
    for (int i = 0; i < 32; ++i) objects[n++] = {nullptr, static_cast<DWORD>(0x30 + i), kButton, 0};
    format = {sizeof(DIDATAFORMAT), sizeof(DIOBJECTDATAFORMAT), DIDF_ABSAXIS, sizeof(DIJOYSTATE),
              static_cast<DWORD>(n), objects};
  }
  return format;
}

std::vector<DWORD> formatOffsets(const std::vector<Object>& objects, const DIDATAFORMAT& format) {
  std::vector<DWORD> offsets(objects.size(), kUnmatched);
  for (DWORD e = 0; e < format.dwNumObjs; ++e) {
    const DIOBJECTDATAFORMAT& entry = format.rgodf[e];
    const DWORD wantInstance = instanceOf(entry.dwType);
    for (size_t i = 0; i < objects.size(); ++i) {
      if (offsets[i] != kUnmatched) continue;  // already taken
      if (entry.pguid && !IsEqualGUID(*entry.pguid, objects[i].type)) continue;
      if (wantInstance != kAnyInstance && wantInstance != instanceOf(objects[i].id)) continue;
      if (!(typeBits(entry.dwType) & typeBits(objects[i].id))) continue;
      offsets[i] = entry.dwOfs;
      break;
    }
  }
  return offsets;
}

std::vector<size_t> reportOrder(const std::vector<DWORD>& offsets) {
  std::vector<size_t> order(offsets.size());
  std::iota(order.begin(), order.end(), size_t{0});
  std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return offsets[a] < offsets[b]; });
  return order;  // kUnmatched is the largest DWORD, so those come last
}

}  // namespace supreme::joystick
