// DirectInput device filter.
//
// Why: the game creates DirectInput 5 (version 0x500) and enumerates every
// device type. On modern PCs DINPUT.dll's enumeration of raw HID devices
// (RGB controllers, multi-interface keyboards, headsets, receivers) corrupts
// the heap and the game crashes in ntdll shortly after start-up. The game
// only ever opens the keyboard and joysticks, so we never let DirectInput
// walk the raw HID device list: the system mouse and keyboard are reported
// with their fixed GUIDs and only the joystick class is enumerated for real.

#include "dinput_filter.hpp"

#include <windows.h>
#include <dinput.h>

#include <cstring>
#include <vector>

#include "iat.hpp"
#include "joystick_format.hpp"
#include "log.hpp"

namespace supreme::dinput {
namespace {

using DirectInputCreateA_t = HRESULT(WINAPI*)(HINSTANCE, DWORD, LPDIRECTINPUTA*, LPUNKNOWN);

DirectInputCreateA_t g_realCreate = nullptr;
DeviceFilter g_filter = DeviceFilter::Joysticks;

constexpr DWORD kSystemMouseType = 0x00000102;     // DIDEVTYPE_MOUSE, as reported by DINPUT for the system mouse
constexpr DWORD kSystemKeyboardType = 0x00000403;  // DIDEVTYPE_KEYBOARD, as reported for the system keyboard

const char* typeName(DWORD devType) {
  switch (GET_DIDEVICE_TYPE(devType)) {
    case DIDEVTYPE_MOUSE: return "mouse";
    case DIDEVTYPE_KEYBOARD: return "keyboard";
    case DIDEVTYPE_JOYSTICK: return "joystick";
    case DIDEVTYPE_DEVICE: return "hid-device";
    default: return "other";
  }
}

struct EnumContext {
  LPDIENUMDEVICESCALLBACKA callback;
  LPVOID userData;
  int reported;
};

BOOL CALLBACK forwardDevice(LPCDIDEVICEINSTANCEA device, LPVOID context) {
  auto* ctx = static_cast<EnumContext*>(context);
  ++ctx->reported;
  SLOG("  device %d: %s '%s'", ctx->reported, typeName(device->dwDevType), device->tszProductName);
  return ctx->callback(device, ctx->userData);
}

BOOL reportSystemDevice(EnumContext& ctx, REFGUID guid, DWORD devType, const char* name) {
  DIDEVICEINSTANCEA device = {};
  device.dwSize = sizeof(device);
  device.guidInstance = guid;
  device.guidProduct = guid;
  device.dwDevType = devType;
  lstrcpynA(device.tszInstanceName, name, MAX_PATH);
  lstrcpynA(device.tszProductName, name, MAX_PATH);
  return forwardDevice(&device, &ctx);
}

bool wants(DWORD requested, DWORD type) { return requested == 0 || requested == type; }

struct AllObjects {
  std::vector<joystick::Object> objects;
  std::vector<DIDEVICEOBJECTINSTANCEA> instances;
};

BOOL CALLBACK collectObject(LPCDIDEVICEOBJECTINSTANCEA object, LPVOID context) {
  auto* all = static_cast<AllObjects*>(context);
  all->objects.push_back({object->guidType, object->dwType});
  // Copy only what DirectInput filled in: a DX3-sized instance is shorter than this header's.
  DIDEVICEOBJECTINSTANCEA copy = {};
  std::memcpy(&copy, object, object->dwSize && object->dwSize < sizeof(copy) ? object->dwSize : sizeof(copy));
  all->instances.push_back(copy);
  return DIENUM_CONTINUE;
}

// Joysticks: HMG_Cetsup_DI.dll enumerates a joystick's objects and files each one under the dwOfs
// EnumObjects reports, then sets c_dfDIJoystick and reads buffered events, which carry data-format
// offsets; an event whose offset it never filed is dropped. Windows reports matching offsets.
// Wine's EnumObjects always reports its internal layout, data format or not, so there only X
// (offset 0 in both) got through: stick Y and every button were dropped (#53). This wrapper
// reports each object's data-format offset instead, paired the way Wine pairs them for events,
// and in data-format order: Wine lists the axes backwards (Ry first) and the game takes its
// steering and stance axes by position (with Ry, the DualSense's R2 at rest, it steered hard left).
// Everything else goes straight to the real device (the game QueryInterfaces for
// IDirectInputDevice2A right after enumerating and uses that from then on).
class JoystickProxy final : public IDirectInputDeviceA {
 public:
  explicit JoystickProxy(IDirectInputDeviceA* real) : real_(real) {}

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, LPVOID* object) override {
    if (!object) return E_POINTER;
    if (riid == IID_IUnknown || riid == IID_IDirectInputDeviceA) {
      *object = this;
      AddRef();
      return S_OK;
    }
    return real_->QueryInterface(riid, object);
  }
  ULONG STDMETHODCALLTYPE AddRef() override {
    real_->AddRef();
    return static_cast<ULONG>(InterlockedIncrement(&refs_));
  }
  ULONG STDMETHODCALLTYPE Release() override {
    ULONG realRefs = real_->Release();
    if (InterlockedDecrement(&refs_) == 0) delete this;
    return realRefs;
  }

  HRESULT STDMETHODCALLTYPE EnumObjects(LPDIENUMDEVICEOBJECTSCALLBACKA callback, LPVOID userData,
                                        DWORD flags) override {
    if (!callback) return real_->EnumObjects(callback, userData, flags);
    // Every object, in the device's own order (the order its data format is matched in).
    AllObjects all;
    HRESULT hr = real_->EnumObjects(collectObject, &all, DIDFT_ALL);
    if (FAILED(hr)) return hr;
    const std::vector<DWORD> offsets = joystick::formatOffsets(all.objects, joystick::standardFormat());

    const bool first = !logged_;
    logged_ = true;
    int changed = 0;
    for (size_t i = 0; i < all.instances.size(); ++i) {
      DIDEVICEOBJECTINSTANCEA& o = all.instances[i];
      // Objects without a place in the format get offsets beyond it, so they can't collide.
      const DWORD ofs = offsets[i] != joystick::kUnmatched ? offsets[i] : 0x1000 + static_cast<DWORD>(i);
      if (first) SLOG("  joystick object '%s' type 0x%08lX: offset 0x%lx -> 0x%lx", o.tszName, o.dwType, o.dwOfs, ofs);
      if (o.dwOfs != ofs) ++changed;
      o.dwOfs = ofs;
    }
    if (first) SLOG("  joystick objects: %zu, offsets changed for %d", all.instances.size(), changed);

    for (size_t i : joystick::reportOrder(offsets)) {
      const DIDEVICEOBJECTINSTANCEA& o = all.instances[i];
      if (flags != DIDFT_ALL && !(DIDFT_GETTYPE(o.dwType) & DIDFT_GETTYPE(flags))) continue;
      if (callback(&o, userData) != DIENUM_CONTINUE) break;
    }
    return DI_OK;
  }

  HRESULT STDMETHODCALLTYPE GetCapabilities(LPDIDEVCAPS caps) override { return real_->GetCapabilities(caps); }
  HRESULT STDMETHODCALLTYPE GetProperty(REFGUID guid, LPDIPROPHEADER header) override {
    return real_->GetProperty(guid, header);
  }
  HRESULT STDMETHODCALLTYPE SetProperty(REFGUID guid, LPCDIPROPHEADER header) override {
    return real_->SetProperty(guid, header);
  }
  HRESULT STDMETHODCALLTYPE Acquire() override { return real_->Acquire(); }
  HRESULT STDMETHODCALLTYPE Unacquire() override { return real_->Unacquire(); }
  HRESULT STDMETHODCALLTYPE GetDeviceState(DWORD size, LPVOID data) override {
    return real_->GetDeviceState(size, data);
  }
  HRESULT STDMETHODCALLTYPE GetDeviceData(DWORD size, LPDIDEVICEOBJECTDATA data, LPDWORD count, DWORD flags) override {
    return real_->GetDeviceData(size, data, count, flags);
  }
  HRESULT STDMETHODCALLTYPE SetDataFormat(LPCDIDATAFORMAT format) override { return real_->SetDataFormat(format); }
  HRESULT STDMETHODCALLTYPE SetEventNotification(HANDLE event) override { return real_->SetEventNotification(event); }
  HRESULT STDMETHODCALLTYPE SetCooperativeLevel(HWND window, DWORD level) override {
    return real_->SetCooperativeLevel(window, level);
  }
  HRESULT STDMETHODCALLTYPE GetObjectInfo(LPDIDEVICEOBJECTINSTANCEA info, DWORD object, DWORD how) override {
    return real_->GetObjectInfo(info, object, how);
  }
  HRESULT STDMETHODCALLTYPE GetDeviceInfo(LPDIDEVICEINSTANCEA info) override { return real_->GetDeviceInfo(info); }
  HRESULT STDMETHODCALLTYPE RunControlPanel(HWND owner, DWORD flags) override {
    return real_->RunControlPanel(owner, flags);
  }
  HRESULT STDMETHODCALLTYPE Initialize(HINSTANCE instance, DWORD version, REFGUID guid) override {
    return real_->Initialize(instance, version, guid);
  }

 private:
  IDirectInputDeviceA* real_;
  LONG refs_ = 1;
  bool logged_ = false;
};

class DirectInputProxy final : public IDirectInputA {
 public:
  explicit DirectInputProxy(IDirectInputA* real) : real_(real) {}

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, LPVOID* object) override {
    if (!object) return E_POINTER;
    if (riid == IID_IUnknown || riid == IID_IDirectInputA) {
      *object = this;
      AddRef();
      return S_OK;
    }
    HRESULT hr = real_->QueryInterface(riid, object);
    SLOG("IDirectInput::QueryInterface for another interface -> 0x%08lX (not filtered)", hr);
    return hr;
  }

  ULONG STDMETHODCALLTYPE AddRef() override {
    real_->AddRef();
    return static_cast<ULONG>(InterlockedIncrement(&refs_));
  }

  ULONG STDMETHODCALLTYPE Release() override {
    ULONG realRefs = real_->Release();
    if (InterlockedDecrement(&refs_) == 0) delete this;
    return realRefs;
  }

  HRESULT STDMETHODCALLTYPE CreateDevice(REFGUID guid, LPDIRECTINPUTDEVICEA* device, LPUNKNOWN outer) override {
    HRESULT hr = real_->CreateDevice(guid, device, outer);
    if (SUCCEEDED(hr) && device && *device) {
      DIDEVICEINSTANCEA info = {};
      info.dwSize = sizeof(info);
      if (SUCCEEDED((*device)->GetDeviceInfo(&info))) {
        SLOG("CreateDevice: %s '%s' -> 0x%08lX", typeName(info.dwDevType), info.tszProductName, hr);
        // Set the game's own format first (Windows then reports data-format offsets, as
        // documented) and hand out the wrapper that makes Wine do the same (#53).
        if (GET_DIDEVICE_TYPE(info.dwDevType) == DIDEVTYPE_JOYSTICK) {
          const HRESULT format = (*device)->SetDataFormat(&joystick::standardFormat());
          SLOG("  joystick: data format set -> 0x%08lX; object offsets reported in it", format);
          *device = new JoystickProxy(*device);
        }
      }
    } else {
      SLOG("CreateDevice -> 0x%08lX", hr);
    }
    return hr;
  }

  HRESULT STDMETHODCALLTYPE EnumDevices(DWORD type, LPDIENUMDEVICESCALLBACKA callback, LPVOID userData,
                                        DWORD flags) override {
    EnumContext ctx{callback, userData, 0};
    SLOG("EnumDevices(type=%lu, flags=0x%lx) filter=%s", type, flags, toString(g_filter));

    if (g_filter == DeviceFilter::All) {
      HRESULT hr = real_->EnumDevices(type, forwardDevice, &ctx, flags);
      SLOG("EnumDevices -> 0x%08lX, %d devices", hr, ctx.reported);
      return hr;
    }

    HRESULT hr = DI_OK;
    const bool systemAllowed = !(flags & DIEDFL_FORCEFEEDBACK);
    if (systemAllowed && wants(type, DIDEVTYPE_MOUSE) &&
        !reportSystemDevice(ctx, GUID_SysMouse, kSystemMouseType, "Mouse")) {
      return DI_OK;
    }
    if (systemAllowed && wants(type, DIDEVTYPE_KEYBOARD) &&
        !reportSystemDevice(ctx, GUID_SysKeyboard, kSystemKeyboardType, "Keyboard")) {
      return DI_OK;
    }
    if (g_filter == DeviceFilter::Joysticks && wants(type, DIDEVTYPE_JOYSTICK)) {
      hr = real_->EnumDevices(DIDEVTYPE_JOYSTICK, forwardDevice, &ctx, flags);
    }
    SLOG("EnumDevices -> 0x%08lX, %d devices", hr, ctx.reported);
    return hr;
  }

  HRESULT STDMETHODCALLTYPE GetDeviceStatus(REFGUID guid) override { return real_->GetDeviceStatus(guid); }
  HRESULT STDMETHODCALLTYPE RunControlPanel(HWND owner, DWORD flags) override {
    return real_->RunControlPanel(owner, flags);
  }
  HRESULT STDMETHODCALLTYPE Initialize(HINSTANCE instance, DWORD version) override {
    return real_->Initialize(instance, version);
  }

 private:
  IDirectInputA* real_;
  LONG refs_ = 1;
};

HRESULT WINAPI hookedDirectInputCreateA(HINSTANCE instance, DWORD version, LPDIRECTINPUTA* out, LPUNKNOWN outer) {
  HRESULT hr = g_realCreate(instance, version, out, outer);
  SLOG("DirectInputCreateA(version=0x%lx) -> 0x%08lX", version, hr);
  if (SUCCEEDED(hr) && out && *out) {
    *out = new DirectInputProxy(*out);
  }
  return hr;
}

}  // namespace

bool install(DeviceFilter filter) {
  g_filter = filter;
  HMODULE inputDriver = GetModuleHandleW(L"HMG_Cetsup_DI.dll");
  if (!inputDriver) {
    SLOG("DirectInput filter: HMG_Cetsup_DI.dll is not loaded");
    return false;
  }
  g_realCreate = reinterpret_cast<DirectInputCreateA_t>(
      patchImport(inputDriver, "DINPUT.dll", "DirectInputCreateA", reinterpret_cast<void*>(&hookedDirectInputCreateA)));
  SLOG("DirectInput filter (%s): %s", toString(filter), g_realCreate ? "installed" : "import not found");
  return g_realCreate != nullptr;
}

}  // namespace supreme::dinput
