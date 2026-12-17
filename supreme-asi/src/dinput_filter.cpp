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

#include "iat.hpp"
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
    if (log::enabled() && SUCCEEDED(hr) && device && *device) {
      DIDEVICEINSTANCEA info = {};
      info.dwSize = sizeof(info);
      if (SUCCEEDED((*device)->GetDeviceInfo(&info))) {
        SLOG("CreateDevice: %s '%s' -> 0x%08lX", typeName(info.dwDevType), info.tszProductName, hr);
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
