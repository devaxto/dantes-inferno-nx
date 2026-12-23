#include "quest_input.h"

#include "quest_pad.h"
#include "quest_xr.h"

#include <android/log.h>
#include <dlfcn.h>

#include <cstdint>

namespace dante_input {
namespace {

constexpr char kTag[] = "DanteQuest";

// Values match SDL 3. SDL_GamepadButton / SDL_GamepadAxis when the virtual device is a gamepad.
constexpr int kSouth = 0, kEast = 1, kWest = 2, kNorth = 3, kBack = 4, kStart = 6;
constexpr int kLeftStick = 7, kRightStick = 8, kLeftShoulder = 9, kRightShoulder = 10;
constexpr int kAxisCount = 6, kButtonCount = 21;
constexpr uint16_t kGamepadType = 1;  // SDL_JOYSTICK_TYPE_GAMEPAD

struct VirtualDesc {
  uint32_t version;
  uint16_t type;
  uint16_t padding;
  uint16_t vendor_id;
  uint16_t product_id;
  uint16_t naxes;
  uint16_t nbuttons;
  uint16_t nballs;
  uint16_t nhats;
  uint16_t ntouchpads;
  uint16_t nsensors;
  uint16_t padding2[2];
  uint32_t button_mask;
  uint32_t axis_mask;
  const char* name;
  const void* touchpads;
  const void* sensors;
  void* userdata;
  void (*Update)(void*);
  void (*SetPlayerIndex)(void*, int);
  bool (*Rumble)(void*, uint16_t, uint16_t);
  bool (*RumbleTriggers)(void*, uint16_t, uint16_t);
  bool (*SetLED)(void*, uint8_t, uint8_t, uint8_t);
  bool (*SendEffect)(void*, const void*, int);
  bool (*SetSensorsEnabled)(void*, bool);
  void (*Cleanup)(void*);
};

void* s_sdl = nullptr;
uint32_t (*s_was_init)(uint32_t) = nullptr;
uint32_t (*s_attach)(const VirtualDesc*) = nullptr;
void* (*s_open)(uint32_t) = nullptr;
bool (*s_set_button)(void*, int, bool) = nullptr;
bool (*s_set_axis)(void*, int, int16_t) = nullptr;
void (*s_update)() = nullptr;
void* s_joystick = nullptr;
bool s_logged = false;

bool load_sdl() {
  if (s_attach) return true;
  s_sdl = dlopen("libSDL3.so", RTLD_NOW);
  if (!s_sdl) return false;
  s_was_init = reinterpret_cast<uint32_t (*)(uint32_t)>(dlsym(s_sdl, "SDL_WasInit"));
  s_attach = reinterpret_cast<uint32_t (*)(const VirtualDesc*)>(dlsym(s_sdl, "SDL_AttachVirtualJoystick"));
  s_open = reinterpret_cast<void* (*)(uint32_t)>(dlsym(s_sdl, "SDL_OpenJoystick"));
  s_set_button = reinterpret_cast<bool (*)(void*, int, bool)>(dlsym(s_sdl, "SDL_SetJoystickVirtualButton"));
  s_set_axis = reinterpret_cast<bool (*)(void*, int, int16_t)>(dlsym(s_sdl, "SDL_SetJoystickVirtualAxis"));
  s_update = reinterpret_cast<void (*)()>(dlsym(s_sdl, "SDL_UpdateJoysticks"));
  return s_was_init && s_attach && s_open && s_set_button && s_set_axis;
}

int16_t axis_from_unit(float value) {
  if (value > 1) value = 1;
  if (value < -1) value = -1;
  return int16_t(value * 32767.0f);
}

}  // namespace

void pump() {
  if (!load_sdl()) return;
  constexpr uint32_t kJoystick = 0x00000200u;  // SDL_INIT_JOYSTICK
  if ((s_was_init(kJoystick) & kJoystick) == 0) return;
  if (!s_joystick) {
    VirtualDesc desc{};
    desc.version = uint32_t(sizeof(VirtualDesc));
    desc.type = kGamepadType;
    desc.vendor_id = 0x045e;
    desc.product_id = 0x028e;
    desc.naxes = kAxisCount;
    desc.nbuttons = kButtonCount;
    desc.button_mask = 0xFFFFFFFFu;
    desc.axis_mask = 0x3Fu;
    desc.name = "Quest Touch";
    const uint32_t id = s_attach(&desc);
    if (!id) return;
    s_joystick = s_open(id);
    if (s_joystick && !s_logged) {
      s_logged = true;
      __android_log_write(ANDROID_LOG_INFO, kTag, "Touch pad attached");
    }
  }
  if (!s_joystick) return;

  dante_vr::Touch touch;
  const bool live = dante_xr::read_pad(touch);
  const dante_vr::XboxPad pad = live ? dante_vr::map_touch(touch) : dante_vr::XboxPad{};
  auto button = [&](int index, uint32_t bit) { s_set_button(s_joystick, index, (pad.buttons & bit) != 0); };
  button(kSouth, dante_vr::kPadA);
  button(kEast, dante_vr::kPadB);
  button(kWest, dante_vr::kPadX);
  button(kNorth, dante_vr::kPadY);
  button(kStart, dante_vr::kPadStart);
  button(kBack, dante_vr::kPadBack);
  button(kLeftStick, dante_vr::kPadL3);
  button(kRightStick, dante_vr::kPadR3);
  button(kLeftShoulder, dante_vr::kPadLB);
  button(kRightShoulder, dante_vr::kPadRB);
  // SDL's gamepad Y axis points down. OpenXR and the Xbox pad point up.
  s_set_axis(s_joystick, 0, pad.lx);
  s_set_axis(s_joystick, 1, int16_t(-pad.ly));
  s_set_axis(s_joystick, 2, pad.rx);
  s_set_axis(s_joystick, 3, int16_t(-pad.ry));
  // Virtual joystick triggers run from released (-32768) to fully pressed (32767).
  s_set_axis(s_joystick, 4, int16_t(int(pad.lt) * 257 - 32768));
  s_set_axis(s_joystick, 5, int16_t(int(pad.rt) * 257 - 32768));
  if (s_update) s_update();
}

}  // namespace dante_input
