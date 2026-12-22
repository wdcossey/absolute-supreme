#pragma once
// The standard joystick data format (c_dfDIJoystick) and which data-format offset each of a
// device's objects gets under it. Pure functions; used by dinput_filter, tested by supreme_tests.
#include <windows.h>
#include <dinput.h>

#include <vector>

namespace supreme::joystick {

// c_dfDIJoystick, entry for entry as HMG_Cetsup_DI.dll's own copy at 0x1000c430: X Y Z Rx Ry Rz,
// two sliders, four POVs, 32 buttons, into a DIJOYSTATE (0x50 bytes).
const DIDATAFORMAT& standardFormat();

// One device object as EnumObjects reports it.
struct Object {
  GUID type;  // guidType
  DWORD id;   // dwType (type, instance and flags)
};

constexpr DWORD kUnmatched = 0xffffffff;

// For each object (in the device's own enumeration order), the offset it has in `format`, or
// kUnmatched. Pairs them the way Wine's dinput does in SetDataFormat (match_device_object) and as
// Windows documents it: each format entry, in order, takes the first object not yet taken whose
// type overlaps the entry's and whose GUID equals the entry's, when the entry names one.
std::vector<DWORD> formatOffsets(const std::vector<Object>& objects, const DIDATAFORMAT& format);

// The order to report objects in: by format offset (X Y Z Rx Ry Rz, sliders, POVs, buttons), as
// Windows lists a joystick; unmatched ones last, in their own order. Wine lists the axes the other
// way round (Ry first), and the game takes its steering / stance axes by position (#53).
std::vector<size_t> reportOrder(const std::vector<DWORD>& offsets);

}  // namespace supreme::joystick
