#pragma once
#include "config.hpp"

namespace supreme::dinput {

// Hooks HMG_Cetsup_DI.dll's import of DINPUT.dll!DirectInputCreateA and hands
// the game a proxy IDirectInputA whose EnumDevices only reports the devices
// allowed by the filter. Returns false if the import could not be patched.
bool install(DeviceFilter filter);

}  // namespace supreme::dinput
