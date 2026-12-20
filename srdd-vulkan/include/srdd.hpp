// The sr.dll <-> srDD_*.dll driver interface of SurRender 3D 1.42, as used by Supreme Snowboarding.
// Layouts and slot order: docs/research/renderer-driver.md (sections 1-3). Shared by the driver and
// its test harness, so the harness calls the driver through the same vtable sr.dll uses.
#pragma once

#include <cstddef>

namespace srdd {

static_assert(sizeof(void*) == 4, "sr.dll is a 32-bit DLL: build for Win32 (x86)");

using K = unsigned long;  // sr.dll's "K" in the mangled names: 32-bit unsigned
using J = long;           // "J": 32-bit signed

constexpr K kApiVersion = 0x128;  // sr.dll refuses drivers below this (spec 1.2 step 3)

// srGERD::e_error (srGERD::errStrings). sr.dll only tests for non-zero.
enum Error : int {
  kOk = 0,
  kInvalidEnum = 1,
  kInvalidValue = 2,
  kWindowOpenFailed = 3,
  kWindowNotOpen = 4,
  kBufferLockFailed = 5,
  kInvalidWindowHandle = 6,
  kSharedContext = 7,
  kContextCreationFailed = 8,
  kNoContext = 9,
};

// ---- Structs (spec section 3). Offsets are checked below. ----

struct OpenInfo {  // 3.1
  K width;         // buffer size
  K height;
  J modeIndex;     // index into getWindowList's list; -1 = windowed
};

struct OpenResult {  // 3.1
  K backBuffers;     // 1 single, 2 double, 3 triple
};

struct WindowInfo {  // 3.1, one display mode
  K width;
  K height;
  K bitsPerPixel;
};

struct WindowInfoList {  // sr.dll copies the entries during the call
  WindowInfo* modes;
  K count;
};

struct DriverInfo {                     // 3.2
  K srApiVersion;                       // in: 0x128
  K debug;                              // in: 1 when sr's debug config bit is on
  void(__cdecl* debugPrint)(const char*);  // in: srGERD::debugWrite
  K driverApiVersion;                   // out
  K driverId;                           // out: e_driverID (DX7 2, GL 3); sr sorts its device list by it
  char name[64];                        // out
  char version[64];                     // out
};

struct Info {           // 3.3; sr.dll pre-fills defaults, the driver overwrites what it knows
  K maxWidth;           // 0x00 largest buffer openWindow accepts
  K maxHeight;          // 0x04
  K subPixelBits;       // 0x08
  K depthBits;          // 0x0c
  float unknown10;      // 0x10 sr default 1.0
  float unknown14;      // 0x14 sr default 65536.0
  K flags;              // 0x18 0x20 = sr may free its texture copy after bindTexture, 0x40 = always build mips
  K unknown1c;          // 0x1c sr default 0x100 (DX7 writes 200)
  float colourQuantum;  // 0x20 sr default 1/255
  K textureMemory;      // 0x24 bytes
  K textureStages;      // 0x28 sr clamps to 2
  K minTextureSize;     // 0x2c
  K maxTextureSize;     // 0x30
  K maxAspectRatio;     // 0x34 1 = square textures only
  K hardwareId;         // 0x38 PCI vendor << 16 | device
  char deviceName[64];        // 0x3c
  char deviceVendor[64];      // 0x7c
  char devicePlatform[64];    // 0xbc
  char driverName[64];        // 0xfc
  char driverVendor[64];      // 0x13c
  char driverVersion[64];     // 0x17c
  char hardwareChipset[64];   // 0x1bc
  char hardwareName[64];      // 0x1fc
  char hardwareVendor[64];    // 0x23c
};

struct PixelFormat {  // 3.4; shifts are bit positions in a little-endian pixel
  unsigned char redBits, redShift;  // index bits / luminance bits for those types
  unsigned char greenBits, greenShift;
  unsigned char blueBits, blueShift;
  unsigned char alphaBits, alphaShift;
  K type;               // 0 direct colour, 2 luminance, 3 colour index
  K bytesPerPixelMinus1;
};

struct PixelFormatList {  // sr.dll converts and copies the entries during the call
  PixelFormat* formats;
  K count;
};

struct Texture {  // 3.5, srDD::Texture (embedded at +0x2c of sr's srGERD::Texture)
  K flags;               // 0x00
  PixelFormat format;    // 0x04
  float priority;        // 0x14
  K lastUse;             // 0x18
  K bytes;               // 0x1c all levels
  K width;               // 0x20 of level firstLevel
  K height;              // 0x24
  K firstLevel;          // 0x28
  K lastLevel;           // 0x2c
  K formatIndex;         // 0x30 into the driver's PixelFormatList
  K hint;                // 0x34
  void* levels[12];      // 0x38 pixel data per absolute level, tightly packed rows
  void* driverHandle;    // 0x68 owned by the driver; sr sets 0 on creation
  K unknown6c;           // 0x6c
  K unknown70;           // 0x70
  K unknown74;           // 0x74
};

struct Palette {  // 3.6
  K* colours;     // 0xAARRGGBB
  K count;        // <= 256
  void* driverHandle;
};

struct TexParms {  // 3.7
  K modes;         // bits 4-5 mag, 6-7 min, 8-9 mip, 10-11 wrap U, 12-13 wrap V
  float unknown;   // -1234567.0 = not set yet
};

struct ViewPort {  // 3.8; top-left origin
  K x, y, width, height;
  double nearZ;    // 0x10
  double farZ;     // 0x18
};

struct Scissor {  // 3.8; also flipFrame's rectangles; right/bottom exclusive, top-left origin
  K x0, y0, x1, y1;
};

struct ClearValues {  // 3.8
  float r, g, b, a;   // 0x00
  float unknown[4];   // 0x10 probably the accumulation clear colour
  double depth;       // 0x20
  K stencil;          // 0x28
};

struct BufferCommand {  // 3.9
  K buffer;             // 0 colour (getBufferPixelFormat), 1 depth (float)
  K op;                 // 0 begin, 1 end, 2/6 read, 3/7 write, 4/8 fill, 5/9 blended write (h/v span)
  void* data;
  K x, y;               // top-left origin
  K count;
};

struct Shader {  // 3.10 srShader: one 32-bit state word
  K bits;
};

struct BufferFlags {  // srFlags<e_buffer>: bit 0 colour, 1 depth, 2 stencil
  K bits;
};

struct Update {  // 3.11
  K changed;       // bit 0 enable bit 0, bit 1 swap interval, bit 2 gamma, bit 3 anti-alias
  float gamma[3];
  float one;
  K swapInterval;
  K antiAlias;
  K enable0;
};

struct Statistics {  // 3.12: ten driver-defined counters
  K counters[10];
};

struct Vector4 {  // srVector4T<float>
  float x, y, z, w;
};

struct Matrix4 {  // srMatrix4T<float>: row-major, column vectors (clip = M * v)
  float m[16];
};

struct VertexArrayInfo {  // 3.13; array i: 0 position, 1 diffuse, 2 specular, 3 fog, 4 uv0, 5 uv1
  K mask;
  K vertexCount;
  K clip;               // srFlags<e_clip>; 0x3f = not pre-clipped
  K components[6];
  K type[6];            // 0 unsigned byte, 1 float
  K stride[6];          // 0 = one constant value
  const void* data[6];  // valid only during the draw call
};

static_assert(sizeof(OpenInfo) == 0xc && sizeof(OpenResult) == 4);
static_assert(sizeof(WindowInfo) == 0xc && sizeof(WindowInfoList) == 8);
static_assert(sizeof(DriverInfo) == 0x94);
static_assert(offsetof(DriverInfo, driverApiVersion) == 0x0c && offsetof(DriverInfo, driverId) == 0x10);
static_assert(offsetof(DriverInfo, name) == 0x14 && offsetof(DriverInfo, version) == 0x54);
static_assert(sizeof(Info) == 0x27c);
static_assert(offsetof(Info, flags) == 0x18 && offsetof(Info, textureMemory) == 0x24);
static_assert(offsetof(Info, textureStages) == 0x28 && offsetof(Info, maxTextureSize) == 0x30);
static_assert(offsetof(Info, maxAspectRatio) == 0x34 && offsetof(Info, hardwareId) == 0x38);
static_assert(offsetof(Info, deviceName) == 0x3c && offsetof(Info, driverName) == 0xfc);
static_assert(offsetof(Info, hardwareChipset) == 0x1bc && offsetof(Info, hardwareVendor) == 0x23c);
static_assert(sizeof(PixelFormat) == 0x10 && offsetof(PixelFormat, type) == 8);
static_assert(sizeof(PixelFormatList) == 8);
static_assert(offsetof(Texture, format) == 0x04 && offsetof(Texture, priority) == 0x14);
static_assert(offsetof(Texture, width) == 0x20 && offsetof(Texture, firstLevel) == 0x28);
static_assert(offsetof(Texture, formatIndex) == 0x30 && offsetof(Texture, levels) == 0x38);
static_assert(offsetof(Texture, driverHandle) == 0x68 && offsetof(Texture, unknown74) == 0x74);
static_assert(sizeof(Palette) == 0xc && sizeof(TexParms) == 8);
static_assert(sizeof(ViewPort) == 0x20 && offsetof(ViewPort, nearZ) == 0x10 && offsetof(ViewPort, farZ) == 0x18);
static_assert(sizeof(Scissor) == 0x10);
static_assert(offsetof(ClearValues, depth) == 0x20 && offsetof(ClearValues, stencil) == 0x28);
static_assert(sizeof(BufferCommand) == 0x18 && offsetof(BufferCommand, count) == 0x14);
static_assert(sizeof(Shader) == 4 && sizeof(BufferFlags) == 4);
static_assert(sizeof(Update) == 0x20 && offsetof(Update, swapInterval) == 0x14 && offsetof(Update, enable0) == 0x1c);
static_assert(sizeof(Statistics) == 0x28);
static_assert(sizeof(Vector4) == 0x10 && sizeof(Matrix4) == 0x40);
static_assert(sizeof(VertexArrayInfo) == 0x6c);
static_assert(offsetof(VertexArrayInfo, components) == 0x0c && offsetof(VertexArrayInfo, type) == 0x24);
static_assert(offsetof(VertexArrayInfo, stride) == 0x3c && offsetof(VertexArrayInfo, data) == 0x54);

// ---- The device: 43 virtual methods in sr.dll's slot order (spec 2.2) ----
// MSVC x86 virtual methods are __thiscall (this in ECX, callee pops). sr.dll passes C++ references;
// they are declared as pointers here (same ABI) so the driver can check them. Slot numbers in the
// comments are the vtable index; do not reorder, and never overload a name (MSVC groups overloads).
class Device {
 public:
  virtual ~Device() = default;                                              // 0  scalar deleting dtor
  virtual void getInfo(Info* info) = 0;                                     // 1
  virtual void getWindowList(WindowInfoList* list) = 0;                     // 2
  virtual void getTextureFormats(PixelFormatList* list) = 0;                // 3
  virtual void getStatistics(Statistics* stats) = 0;                        // 4
  virtual void resetStatistics() = 0;                                       // 5
  virtual void extCommand(K command, void* data, K size) = 0;               // 6
  virtual int isBusy() = 0;                                                 // 7
  virtual Error openWindow(const OpenInfo* info, OpenResult* result) = 0;   // 8
  virtual void closeWindow() = 0;                                           // 9
  virtual void beginFrame() = 0;                                            // 10
  virtual void endFrame() = 0;                                              // 11
  virtual void flushFrame() = 0;                                            // 12
  virtual void flipFrame(const Scissor* dst, const Scissor* src, K count) = 0;  // 13
  virtual void clearBuffers(const BufferFlags* flags) = 0;                  // 14
  virtual Error bufferOp(const BufferCommand* command) = 0;                 // 15
  virtual void update(const Update* update) = 0;                            // 16
  virtual void setScissor(const Scissor* scissor) = 0;                      // 17
  virtual void setViewPort(const ViewPort* viewport) = 0;                   // 18
  virtual void setClearValues(const ClearValues* values) = 0;               // 19
  virtual void setFogColor(const Vector4* colour) = 0;                      // 20
  virtual void setShader(const Shader* shader) = 0;                         // 21
  virtual void setTextureParameters(K stage, const TexParms* parms) = 0;    // 22
  virtual void bindTexture(K stage, Texture* texture) = 0;                  // 23
  virtual void deleteTexture(Texture* texture) = 0;                         // 24
  virtual void texImage(Texture* texture, K level) = 0;                     // 25
  virtual void texSubImage(Texture* texture, K level, K x0, K y0, K x1, K y1) = 0;  // 26
  virtual void setGlobalPalette(K* argb, K count) = 0;                      // 27
  virtual void bindPalette(Palette* palette) = 0;                           // 28
  virtual void deletePalette(Palette* palette) = 0;                         // 29
  virtual Error createContext(K hwnd) = 0;                                  // 30
  virtual void deleteContext() = 0;                                         // 31
  virtual void getDriverInfo(DriverInfo* info) = 0;                         // 32
  virtual void fence() = 0;                                                 // 33
  virtual void getBufferPixelFormat(PixelFormat* format) = 0;               // 34
  virtual void preBindTexture(K stage, Texture* texture) = 0;               // 35
  virtual void setPolygonMode(K mode) = 0;                                  // 36 0 points, 1 lines, 2 fill
  virtual void setCullMode(K mode) = 0;                                     // 37 0 none, 1 back, 2 front
  virtual void setProjectionMatrix(const Matrix4* matrix, K type) = 0;      // 38
  virtual void setVertexArrayInfo(const VertexArrayInfo* info) = 0;         // 39
  virtual void drawElements(K primitive, K count, K indexType, const void* indices) = 0;  // 40
  virtual void drawArrays(K primitive, J first, K count) = 0;               // 41
  virtual void setPolygonOffset(J offset) = 0;                              // 42
};

constexpr int kSlotCount = 43;

// Slot names in vtable order (srDebugDD::funcName), for logs and the harness.
inline constexpr const char* kSlotNames[kSlotCount] = {
    "destructor",       "getInfo",          "getWindowList",       "getTextureFormats", "getStatistics",
    "resetStatistics",  "extCommand",       "isBusy",              "openWindow",        "closeWindow",
    "beginFrame",       "endFrame",         "flushFrame",          "flipFrame",         "clearBuffers",
    "bufferOp",         "update",           "setScissor",          "setViewPort",       "setClearValues",
    "setFogColor",      "setShader",        "setTextureParameters", "bindTexture",      "deleteTexture",
    "texImage",         "texSubImage",      "setGlobalPalette",    "bindPalette",       "deletePalette",
    "createContext",    "deleteContext",    "getDriverInfo",       "fence",             "getBufferPixelFormat",
    "preBindTexture",   "setPolygonMode",   "setCullMode",         "setProjectionMatrix", "setVertexArrayInfo",
    "drawElements",     "drawArrays",       "setPolygonOffset",
};

// ---- The six exports (spec 1.3), all __cdecl with undecorated names ----
using GetDriverApiVersionFn = K(__cdecl*)();
using GetDriverNameFn = const char*(__cdecl*)();
using ConfigureDriverFn = void(__cdecl*)(const char* options);
using GetDeviceCountFn = K(__cdecl*)();
using GetDeviceNameFn = const char*(__cdecl*)(K index);
using InitDeviceFn = Device*(__cdecl*)(K index);

}  // namespace srdd
