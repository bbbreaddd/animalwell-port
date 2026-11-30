#include "game_platform.hpp"
#include "assets.hpp"
#include "vorbis_stream.h"
#include "cpu.h"
#include <SDL.h>
#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <filesystem>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <unistd.h>
#include <vector>
namespace {
struct Stream {
  static constexpr size_t capacity = 16384;
  std::shared_ptr<AwVorbisSource> source;
  const size_t frames;
  const unsigned channels;
  const bool loop;
  std::unique_ptr<stb_vorbis, decltype(&stb_vorbis_close)> decoder{
      nullptr, stb_vorbis_close};
  // Frame numbers stay monotonic across loops so the mixer can interpolate
  // across the seam. The SDL device lock protects the ring and its cursors.
  std::array<int16_t, capacity * 2> pcm;
  size_t begin = 0, end = 0, consumed = 0;
  bool failed = false;

  Stream(std::shared_ptr<AwVorbisSource> src, size_t length, unsigned count,
         bool repeat)
      : source(std::move(src)), frames(length), channels(count), loop(repeat) {}
};

struct Voice {
  unsigned rate = 0, channels = 0, bus = 0;
  const int16_t *pcm = nullptr;
  std::shared_ptr<Stream> stream;
  size_t frames = 0;
  double position = 0;
  float volume = 1, frequency = 1, pan = 0.5f;
  bool playing = false, loop = false, pan_set = false;
};
struct Platform {
  std::filesystem::path save;
  SDL_GameController *controller = nullptr;
  SDL_AudioDeviceID audio = 0;
  uint16_t current = 0, previous = 0;
  std::array<Uint8, SDL_NUM_SCANCODES> keys{}, previous_keys{};
  std::array<int, 4> axes{}, previous_axes{};
  bool mouse_pressed = false;
  unsigned mouse_buttons = 0;
  std::vector<std::unique_ptr<Voice>> voices;
  std::vector<Voice *> bank;
  std::array<float, 5> bus_volume{1, 1, 1, 1, 1};
  float master_volume = 1;
  std::mutex stream_mutex;
  std::condition_variable stream_ready;
  bool stream_wake = false;
  std::jthread stream_worker;
  void wake_stream() {
    {
      std::lock_guard lock(stream_mutex);
      stream_wake = true;
    }
    stream_ready.notify_one();
  }
  ~Platform() {
    if (stream_worker.joinable()) {
      stream_worker.request_stop();
      wake_stream();
      stream_worker.join();
    }
    if (audio && SDL_WasInit(SDL_INIT_AUDIO))
      SDL_CloseAudioDevice(audio);
    if (controller && SDL_WasInit(SDL_INIT_GAMECONTROLLER))
      SDL_GameControllerClose(controller);
  }
};
std::unique_ptr<Platform> platform;
void mix(void *user, Uint8 *stream, int bytes) {
  auto &p = *static_cast<Platform *>(user);
  auto *out = reinterpret_cast<float *>(stream);
  const int count = bytes / int(sizeof(float) * 2);
  std::fill(out, out + count * 2, 0.0f);
  for (auto &item : p.voices) {
    auto &v = *item;
    auto *clip = v.stream.get();
    if (!v.playing || (!v.pcm && !clip) || !v.frames)
      continue;
    const float gain = v.volume * p.bus_volume[v.bus] * p.master_volume;
    const double step = double(v.rate) / 48000 * v.frequency;
    for (int i = 0; i < count; ++i) {
      if (v.position >= v.frames && !(clip && v.loop)) {
        if (v.loop)
          v.position = std::fmod(v.position, double(v.frames));
        else {
          v.playing = false;
          break;
        }
      }
      size_t index = size_t(v.position), next = index + 1;
      if (next >= v.frames && !(clip && v.loop))
        next = v.loop ? 0 : index;
      if (clip && (index < clip->begin || next >= clip->end))
        break;
      const auto *pcm = v.pcm;
      const size_t first_frame = clip ? index % Stream::capacity : index;
      const size_t next_frame = clip ? next % Stream::capacity : next;
      if (clip)
        pcm = clip->pcm.data();
      const float fraction = float(v.position - index);
      auto sample = [&](unsigned channel) {
        float a = pcm[first_frame * v.channels + channel] / 32768.0f,
              b = pcm[next_frame * v.channels + channel] / 32768.0f;
        return a + (b - a) * fraction;
      };
      float left = sample(0), right = v.channels == 2 ? sample(1) : left;
      if (v.pan_set) {
        if (v.channels == 1) {
          left *= 1 - v.pan;
          right *= v.pan;
        } else {
          float pan = v.pan * 2 - 1;
          if (pan < 0) {
            left += right * (-pan);
            right *= 1 + pan;
          } else {
            right += left * pan;
            left *= 1 - pan;
          }
        }
      }
      out[i * 2] += left * gain;
      out[i * 2 + 1] += right * gain;
      v.position += step;
    }
    if (clip) {
      clip->consumed = size_t(v.position);
      if (clip->failed && clip->consumed + 1 >= clip->end)
        v.playing = false;
    }
  }
  for (int i = 0; i < count * 2; ++i)
    out[i] = std::clamp(out[i], -1.0f, 1.0f);
}
struct AudioLock {
  SDL_AudioDeviceID device;
  explicit AudioLock(SDL_AudioDeviceID d) : device(d) {
    if (d)
      SDL_LockAudioDevice(d);
  }
  ~AudioLock() {
    if (device)
      SDL_UnlockAudioDevice(device);
  }
};
void fill_stream(Platform &p, Stream &stream) {
  constexpr size_t chunk_frames = 4096;
  size_t end, count;
  {
    AudioLock lock(p.audio);
    if (stream.failed)
      return;
    end = stream.end;
    stream.begin = std::min(stream.consumed, end);
    count = std::min(chunk_frames, Stream::capacity - (end - stream.begin));
  }
  if (!stream.loop)
    count = std::min(count, stream.frames - end);
  if (!count)
    return;

  bool ready;
  if (!stream.decoder) {
    stream.decoder.reset(aw_vorbis_open(stream.source.get()));
    ready = bool(stream.decoder);
  } else {
    ready = end % stream.frames != 0 ||
            stb_vorbis_seek_start(stream.decoder.get());
  }
  count = std::min(count, stream.frames - end % stream.frames);
  std::array<int16_t, chunk_frames * 2> pcm;
  const size_t n = ready ? stb_vorbis_get_samples_short_interleaved(
                              stream.decoder.get(), stream.channels,
                              pcm.data(), int(count * stream.channels))
                         : 0;
  if (n != count)
    std::fprintf(stderr, "Native Vorbis stream ended early at frame %zu\n",
                 end + n);

  AudioLock lock(p.audio);
  const size_t offset = end % Stream::capacity;
  const size_t first = std::min(n, Stream::capacity - offset);
  std::copy_n(pcm.data(), first * stream.channels,
              stream.pcm.data() + offset * stream.channels);
  std::copy_n(pcm.data() + first * stream.channels, (n - first) * stream.channels,
              stream.pcm.data());
  stream.end += n;
  stream.failed = n != count;
}

void stream_audio(Platform &p, std::stop_token stop) {
  std::vector<std::shared_ptr<Stream>> active, finished;
  while (!stop.stop_requested()) {
    {
      AudioLock lock(p.audio);
      for (auto &voice : p.voices) {
        if (!voice->stream)
          continue;
        if (voice->playing)
          active.push_back(voice->stream);
        else
          finished.push_back(std::move(voice->stream));
      }
    }
    finished.clear();
    for (auto &stream : active)
      fill_stream(p, *stream);
    const bool playing = !active.empty();
    active.clear();

    std::unique_lock lock(p.stream_mutex);
    auto wake = [&] { return p.stream_wake || stop.stop_requested(); };
    if (playing)
      p.stream_ready.wait_for(lock, std::chrono::milliseconds(4), wake);
    else
      p.stream_ready.wait(lock, wake);
    p.stream_wake = false;
  }
}

Voice *voice(Platform &p, uint64_t handle) {
  if (handle <= 39) {
    if (handle >= p.bank.size())
      return nullptr;
    return p.bank[handle];
  }
  for (auto &v : p.voices)
    if (reinterpret_cast<uintptr_t>(v.get()) == handle)
      return v.get();
  throw std::runtime_error("Unknown native audio voice");
}
void controller_open(Platform &p) {
  if (p.controller && SDL_GameControllerGetAttached(p.controller))
    return;
  if (p.controller) {
    SDL_GameControllerClose(p.controller);
    p.controller = nullptr;
  }
  for (int i = 0; i < SDL_NumJoysticks(); ++i) {
    const char *name = SDL_JoystickNameForIndex(i);
    if (name && std::string(name) == "Anbernic RG35XX-Plus Controller") {
      char guid[33];
      SDL_JoystickGetGUIDString(SDL_JoystickGetDeviceGUID(i), guid,
                                sizeof(guid));
      std::string mapping =
          std::string(guid) +
          ",Anbernic RG35XX-Plus "
          "Controller,a:b3,b:b4,x:b6,y:b5,back:b9,start:b10,guide:b11,"
          "leftshoulder:b7,rightshoulder:b8,dpup:h0.1,dpdown:h0.4,dpleft:h0.8,"
          "dpright:h0.2,platform:Linux,";
      if (SDL_GameControllerAddMapping(mapping.c_str()) < 0)
        throw std::runtime_error(SDL_GetError());
    }
    if (SDL_IsGameController(i)) {
      p.controller = SDL_GameControllerOpen(i);
      if (p.controller)
        break;
    }
  }
}
bool virtual_key(const std::array<Uint8, SDL_NUM_SCANCODES> &keys,
                 unsigned key) {
  SDL_Scancode code = SDL_SCANCODE_UNKNOWN;
  if (key >= 0x41 && key <= 0x5a)
    code = SDL_GetScancodeFromKey(SDL_Keycode(key + 0x20));
  else if (key >= 0x30 && key <= 0x39)
    code = SDL_GetScancodeFromKey(SDL_Keycode(key));
  else if (key >= 0x70 && key <= 0x7b)
    code = SDL_Scancode(SDL_SCANCODE_F1 + key - 0x70);
  else if (key >= 0x7c && key <= 0x87)
    code = SDL_Scancode(SDL_SCANCODE_F13 + key - 0x7c);
  else
    switch (key) {
    case 0x08:
      code = SDL_SCANCODE_BACKSPACE;
      break;
    case 0x09:
      code = SDL_SCANCODE_TAB;
      break;
    case 0x0d:
      code = SDL_SCANCODE_RETURN;
      break;
    case 0x10:
      return keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT];
    case 0x11:
      return keys[SDL_SCANCODE_LCTRL] || keys[SDL_SCANCODE_RCTRL];
    case 0x12:
      return keys[SDL_SCANCODE_LALT] || keys[SDL_SCANCODE_RALT];
    case 0x13:
      code = SDL_SCANCODE_PAUSE;
      break;
    case 0x14:
      code = SDL_SCANCODE_CAPSLOCK;
      break;
    case 0x1b:
      code = SDL_SCANCODE_ESCAPE;
      break;
    case 0x20:
      code = SDL_SCANCODE_SPACE;
      break;
    case 0x21:
      code = SDL_SCANCODE_PAGEUP;
      break;
    case 0x22:
      code = SDL_SCANCODE_PAGEDOWN;
      break;
    case 0x23:
      code = SDL_SCANCODE_END;
      break;
    case 0x24:
      code = SDL_SCANCODE_HOME;
      break;
    case 0x25:
      code = SDL_SCANCODE_LEFT;
      break;
    case 0x26:
      code = SDL_SCANCODE_UP;
      break;
    case 0x27:
      code = SDL_SCANCODE_RIGHT;
      break;
    case 0x28:
      code = SDL_SCANCODE_DOWN;
      break;
    case 0x2d:
      code = SDL_SCANCODE_INSERT;
      break;
    case 0x2e:
      code = SDL_SCANCODE_DELETE;
      break;
    case 0xa0:
      code = SDL_SCANCODE_LSHIFT;
      break;
    case 0xa1:
      code = SDL_SCANCODE_RSHIFT;
      break;
    case 0xa2:
      code = SDL_SCANCODE_LCTRL;
      break;
    case 0xa3:
      code = SDL_SCANCODE_RCTRL;
      break;
    case 0xa4:
      code = SDL_SCANCODE_LALT;
      break;
    case 0xa5:
      code = SDL_SCANCODE_RALT;
      break;
    }
  return code != SDL_SCANCODE_UNKNOWN && keys[code];
}
bool direction(const std::array<int, 4> &axes, unsigned mask) {
  switch (mask) {
  case 1:
    return axes[1] > 19999;
  case 2:
    return axes[1] < -20000;
  case 4:
    return axes[0] < -20000;
  case 8:
    return axes[0] > 19999;
  case 16:
    return axes[3] > 19999;
  case 32:
    return axes[3] < -20000;
  case 64:
    return axes[2] < -20000;
  case 128:
    return axes[2] > 19999;
  default:
    return false;
  }
}
float stick_axis(int value) {
  if (value >= 7850)
    return float(value - 7849) / float(32767 - 7849);
  if (value <= -7850)
    return float(value + 7849) / float(32768 - 7849);
  return 0;
}
uint16_t input(Platform &p) {
  const Uint8 *k = SDL_GetKeyboardState(nullptr);
  uint16_t bits = 0;
  auto key = [&](uint16_t bit, std::initializer_list<SDL_Scancode> keys) {
    for (auto code : keys)
      if (k[code])
        bits |= bit;
  };
  key(1, {SDL_SCANCODE_UP, SDL_SCANCODE_W});
  key(2, {SDL_SCANCODE_DOWN, SDL_SCANCODE_S});
  key(4, {SDL_SCANCODE_LEFT, SDL_SCANCODE_A});
  key(8, {SDL_SCANCODE_RIGHT, SDL_SCANCODE_D});
  key(0x10, {SDL_SCANCODE_ESCAPE, SDL_SCANCODE_P});
  key(0x20, {SDL_SCANCODE_M, SDL_SCANCODE_V});
  key(0x100, {SDL_SCANCODE_1});
  key(0x200, {SDL_SCANCODE_3});
  key(0x1000, {SDL_SCANCODE_SPACE});
  key(0x2000, {SDL_SCANCODE_RETURN, SDL_SCANCODE_Q, SDL_SCANCODE_Z,
               SDL_SCANCODE_BACKSPACE});
  key(0x4000, {SDL_SCANCODE_E, SDL_SCANCODE_X});
  key(0x8000,
      {SDL_SCANCODE_R, SDL_SCANCODE_I, SDL_SCANCODE_C, SDL_SCANCODE_TAB});
  if (p.controller) {
    for (auto [button, bit] : {std::pair{SDL_CONTROLLER_BUTTON_DPAD_UP, 1},
                               {SDL_CONTROLLER_BUTTON_DPAD_DOWN, 2},
                               {SDL_CONTROLLER_BUTTON_DPAD_LEFT, 4},
                               {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, 8},
                               {SDL_CONTROLLER_BUTTON_START, 0x10},
                               {SDL_CONTROLLER_BUTTON_BACK, 0x20},
                               {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, 0x100},
                               {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, 0x200},
                               {SDL_CONTROLLER_BUTTON_A, 0x2000},
                               {SDL_CONTROLLER_BUTTON_B, 0x1000},
                               {SDL_CONTROLLER_BUTTON_X, 0x8000},
                               {SDL_CONTROLLER_BUTTON_Y, 0x4000}})
      if (SDL_GameControllerGetButton(p.controller, button))
        bits |= bit;
  }
  return bits;
}
} // namespace
extern "C" int aw_platform_init(const char *directory) {
  try {
    if (platform)
      throw std::runtime_error("Platform already initialized");
    platform = std::make_unique<Platform>();
    auto &p = *platform;
    std::filesystem::create_directories(directory);
    p.save = std::filesystem::path(directory) / "animalwell.sav";
    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER | SDL_INIT_AUDIO))
      throw std::runtime_error(SDL_GetError());
    controller_open(p);
    SDL_AudioSpec desired{}, got{};
    desired.freq = 48000;
    desired.format = AUDIO_F32SYS;
    desired.channels = 2;
    desired.samples = 1024;
    desired.callback = mix;
    desired.userdata = &p;
    p.audio = SDL_OpenAudioDevice(nullptr, 0, &desired, &got, 0);
    if (!p.audio)
      throw std::runtime_error(SDL_GetError());
    p.stream_worker = std::jthread([&p](std::stop_token stop) { stream_audio(p, stop); });
    SDL_PauseAudioDevice(p.audio, 0);
    std::fprintf(stderr, "Native platform: controller=%s audio=%s saves=%s\n",
                 p.controller ? SDL_GameControllerName(p.controller)
                              : "keyboard",
                 SDL_GetCurrentAudioDriver(), p.save.c_str());
    return 1;
  } catch (const std::exception &e) {
    std::fprintf(stderr, "Platform initialization failed: %s\n", e.what());
    aw_platform_shutdown();
    return 0;
  }
}
extern "C" int aw_platform_poll() {
  if (!platform)
    return 0;
  auto &p = *platform;
  bool quit = false;
  SDL_Event event;
  while (SDL_PollEvent(&event)) {
    if (event.type == SDL_QUIT)
      quit = true;
    if (event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_F10)
      quit = true;
  }
  controller_open(p);
  p.previous = p.current;
  p.previous_keys = p.keys;
  std::copy_n(SDL_GetKeyboardState(nullptr), p.keys.size(), p.keys.begin());
  p.previous_axes = p.axes;
  p.axes.fill(0);
  if (p.controller) {
    p.axes[0] =
        SDL_GameControllerGetAxis(p.controller, SDL_CONTROLLER_AXIS_LEFTX);
    p.axes[1] = std::clamp(-int(SDL_GameControllerGetAxis(
                               p.controller, SDL_CONTROLLER_AXIS_LEFTY)),
                           -32768, 32767);
    p.axes[2] =
        SDL_GameControllerGetAxis(p.controller, SDL_CONTROLLER_AXIS_RIGHTX);
    p.axes[3] = std::clamp(-int(SDL_GameControllerGetAxis(
                               p.controller, SDL_CONTROLLER_AXIS_RIGHTY)),
                           -32768, 32767);
  }
  p.current = input(p);
  unsigned old = p.mouse_buttons;
  p.mouse_buttons = SDL_GetMouseState(nullptr, nullptr);
  p.mouse_pressed =
      (p.mouse_buttons & SDL_BUTTON_LMASK) && !(old & SDL_BUTTON_LMASK);
  return !quit;
}
extern "C" void aw_platform_shutdown() {
  if (!platform)
    return;
  platform.reset();
  SDL_QuitSubSystem(SDL_INIT_GAMECONTROLLER | SDL_INIT_AUDIO);
}
extern "C" int aw_platform_call(CPU *c, size_t offset) {
  if (!platform)
    return 0;
  try {
    auto &p = *platform;
    switch (offset) {
    case 0x0: {
      c->rax = 0;
      SDL_Locale *locales = SDL_GetPreferredLocales();
      if (locales && locales[0].language) {
        std::string language = locales[0].language;
        for (auto [code, id] : {std::pair{"es", 1},
                                {"fr", 2},
                                {"it", 3},
                                {"de", 4},
                                {"zh", 5},
                                {"ja", 6},
                                {"ko", 7},
                                {"pt", 8},
                                {"uk", 9},
                                {"ru", 10}})
          if (language == code)
            c->rax = id;
      }
      SDL_free(locales);
      return 1;
    }
    case 0x10:
      // The original absent-Steam branch leaves the persona-name buffer
      // untouched.
      return 1;
    case 0x18:
      c->rax = 0;
      return 1;
    case 0x20:
      // The original speech worker completes without output when no service
      // is available; its submission callback still reports completion.
      c->rax = 1;
      return 1;
    case 0x268:
      c->rax = 0;
      return 1;
    case 0x290:
    case 0x298:
      // The original callbacks have no side effects without UserStats.
      return 1;
    case 0x28:
      // No native speech-synthesis service is registered.
      c->rax = 0;
      return 1;
    case 0x128:
      c->rax = p.controller ? 3 : 1;
      return 1;
    case 0x8: {
      std::time_t now = std::time(nullptr);
      std::tm local{};
      if (!localtime_r(&now, &local))
        throw std::runtime_error("Local time unavailable");
      c->rax =
          uint16_t(local.tm_year + 1900) | (uint64_t(local.tm_mon + 1) << 16) |
          (uint64_t(local.tm_mday) << 24) | (uint64_t(local.tm_hour) << 32) |
          (uint64_t(local.tm_min) << 40) | (uint64_t(local.tm_sec) << 48);
      return 1;
    }
    case 0xa0:
      c->rax = bool(p.current & uint16_t(c->rcx));
      return 1;
    case 0xa8:
      c->rax = bool((p.current & ~p.previous) & uint16_t(c->rcx));
      return 1;
    case 0xb0:
      c->rax = bool((p.previous & ~p.current) & uint16_t(c->rcx));
      return 1;
    case 0xe8:
      if (p.mouse_pressed) {
        int x, y;
        SDL_GetMouseState(&x, &y);
        wr32(c->rcx, x);
        wr32(c->rcx + 4, y);
      }
      c->rax = p.mouse_pressed;
      return 1;
    case 0xf0: {
      int x, y;
      SDL_GetMouseState(&x, &y);
      wr32(c->rcx, x);
      wr32(c->rcx + 4, y);
      c->rax = c->rcx;
      return 1;
    }
    case 0x100:
      c->rax = virtual_key(p.keys, uint8_t(c->rcx));
      return 1;
    case 0x108:
      c->rax = virtual_key(p.keys, uint8_t(c->rcx)) &&
               !virtual_key(p.previous_keys, uint8_t(c->rcx));
      return 1;
    case 0x110:
      c->rax = !virtual_key(p.keys, uint8_t(c->rcx)) &&
               virtual_key(p.previous_keys, uint8_t(c->rcx));
      return 1;
    case 0xb8:
      c->rax = direction(p.axes, uint16_t(c->rcx));
      return 1;
    case 0xc0:
      c->rax = direction(p.axes, uint16_t(c->rcx)) &&
               !direction(p.previous_axes, uint16_t(c->rcx));
      return 1;
    case 0xc8:
      c->rax = !direction(p.axes, uint16_t(c->rcx)) &&
               direction(p.previous_axes, uint16_t(c->rcx));
      return 1;
    case 0xd8:
      c->xmm[0].f[0] = stick_axis(p.axes[0]);
      return 1;
    case 0xe0:
      c->xmm[0].f[0] = stick_axis(p.axes[1]);
      return 1;
    case 0xd0:
      if (p.controller && SDL_GameControllerHasRumble(p.controller)) {
        // Match the PC callback's CVTTSS2SI followed by a 16-bit store.
        auto motor = [](float value) -> uint16_t {
          float scaled = value * 65535.0f;
          if (!std::isfinite(scaled) || scaled < -2147483648.0f ||
              scaled >= 2147483648.0f)
            return 0;
          return uint16_t(int32_t(scaled));
        };
        if (SDL_GameControllerRumble(p.controller, motor(c->xmm[0].f[0]),
                                     motor(c->xmm[1].f[0]), SDL_MAX_UINT32))
          throw std::runtime_error(SDL_GetError());
      }
      return 1;
    case 0xf8:
      if (p.controller && SDL_GameControllerHasLED(p.controller)) {
        if (SDL_GameControllerSetLED(p.controller, uint8_t(c->rcx),
                                     uint8_t(c->rdx), uint8_t(c->r8)))
          throw std::runtime_error(SDL_GetError());
      }
      return 1;
    case 0x120: {
      int x, y;
      SDL_GetMouseState(&x, &y);
      wr32(c->rcx, x);
      wr32(c->rcx + 4, y);
      c->rax = c->rcx;
      return 1;
    }
    case 0x130: {
      const char *name =
          p.controller ? SDL_GameControllerName(p.controller) : "Keyboard";
      char *converted =
          SDL_iconv_string("UTF-16LE", "UTF-8", name, std::strlen(name) + 1);
      if (!converted)
        throw std::runtime_error("Controller name conversion failed");
      size_t bytes = 0;
      while (bytes < 254 && (converted[bytes] || converted[bytes + 1]))
        bytes += 2;
      if (bytes >= 2) {
        uint16_t last = uint8_t(converted[bytes - 2]) |
                        (uint16_t(uint8_t(converted[bytes - 1])) << 8);
        if (last >= 0xd800 && last <= 0xdbff)
          bytes -= 2;
      }
      std::memcpy(reinterpret_cast<void *>(c->rcx), converted, bytes);
      wr16(c->rcx + bytes, 0);
      wr8(c->rcx + 0x100, p.controller ? 3 : 1);
      SDL_free(converted);
      return 1;
    }
    case 0x138:
      c->rax = std::filesystem::is_regular_file(p.save);
      return 1;
    case 0x140: {
      size_t size = uint32_t(c->rdx);
      if (!size || size > 16 * 1024 * 1024)
        throw std::runtime_error("Invalid game save size");
      auto temporary = p.save;
      temporary += ".staging";
      int descriptor = open(temporary.c_str(),
                            O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
      if (descriptor < 0)
        throw std::runtime_error("Cannot create game save staging file");
      struct SaveFile {
        int descriptor;
        std::filesystem::path path;
        ~SaveFile() {
          if (descriptor >= 0)
            close(descriptor);
          std::error_code error;
          std::filesystem::remove(path, error);
        }
      } file{descriptor, temporary};
      size_t offset = 0;
      while (offset < size) {
        auto count = ::write(descriptor,
                             reinterpret_cast<const uint8_t *>(c->rcx) + offset,
                             size - offset);
        if (count < 0 && errno == EINTR)
          continue;
        if (count <= 0)
          throw std::runtime_error("Cannot write game save");
        offset += size_t(count);
      }
      if (fsync(descriptor))
        throw std::runtime_error("Cannot flush game save");
      int close_result = close(descriptor);
      file.descriptor = -1;
      if (close_result)
        throw std::runtime_error("Cannot close game save");
      std::filesystem::rename(temporary, p.save);
      return 1;
    }
    case 0x148: {
      size_t size = uint32_t(c->rdx);
      if (size > 16 * 1024 * 1024 || (size && !c->rcx))
        throw std::runtime_error("Invalid game save read buffer");
      // OPEN_ALWAYS/ReadFile preserves bytes beyond a short or empty read.
      int file = open(p.save.c_str(), O_RDONLY | O_CREAT | O_CLOEXEC, 0600);
      if (file < 0) {
        std::fprintf(stderr, "Cannot open game save: %s\n", std::strerror(errno));
        return 1;
      }
      size_t offset = 0;
      while (offset < size) {
        ssize_t count = read(file, reinterpret_cast<uint8_t *>(c->rcx) + offset,
                             size - offset);
        if (count < 0 && errno == EINTR) continue;
        if (count < 0)
          std::fprintf(stderr, "Cannot read game save: %s\n", std::strerror(errno));
        if (count <= 0) break;
        offset += size_t(count);
      }
      close(file);
      return 1;
    }
    case 0x150: {
      if (unlink(p.save.c_str()) == 0) {
        if (uint32_t(c->rdx))
          std::memset(reinterpret_cast<void *>(c->rcx), 0, uint32_t(c->rdx));
      } else if (errno != ENOENT) {
        std::fprintf(stderr, "Cannot delete game save: %s\n", std::strerror(errno));
      }
      return 1;
    }
    default:
      break;
    }
    if (offset < 0x30 || offset > 0x98)
      return 0;
    AudioLock lock(p.audio);
    switch (offset) {
    case 0x30: {
      unsigned rate = uint32_t(c->rcx), bits = uint16_t(c->rdx),
               channels = uint16_t(c->r8), bus = uint32_t(c->r9);
      if (rate < 8000 || rate > 192000 || bits != 16 ||
          (channels != 1 && channels != 2) || bus >= 5)
        throw std::runtime_error("Unsupported source voice format");
      auto v = std::make_unique<Voice>();
      v->rate = rate;
      v->channels = channels;
      v->bus = bus;
      auto *pointer = v.get();
      p.voices.push_back(std::move(v));
      if (bus == 3 || bus == 4) {
        if (p.bank.size() >= 40)
          throw std::runtime_error("Audio voice bank exhausted");
        c->rax = p.bank.size();
        p.bank.push_back(pointer);
      } else
        c->rax = reinterpret_cast<uintptr_t>(pointer);
      return 1;
    }
    case 0x48: {
      auto *v = voice(p, c->rdx);
      if (!v)
        return 1;
      auto d = c->rcx;
      uint64_t bytes = rd32(d + 8);
      unsigned rate = rd32(d + 12), channels = rd16(d + 16);
      if (rate != v->rate || channels != v->channels || bytes % (channels * 2))
        throw std::runtime_error("Audio descriptor/voice format mismatch");
      const auto *pcm = reinterpret_cast<const int16_t *>(rd64(d));
      const size_t frames = bytes / (channels * 2);
      const bool loop = rd8(d + 24) != 0;
      std::shared_ptr<Stream> stream;
      if (auto *source = aw_vorbis_acquire(pcm)) {
        auto retained = std::shared_ptr<AwVorbisSource>(source, aw_vorbis_release);
        stream = std::make_shared<Stream>(std::move(retained), frames, channels, loop);
      }
      v->pcm = stream ? nullptr : pcm;
      v->stream = std::move(stream);
      v->frames = frames;
      v->position = 0;
      v->loop = loop;
      v->playing = pcm && frames;
      if (v->stream)
        p.wake_stream();
      return 1;
    }
    case 0x50: {
      auto *v = voice(p, c->rcx);
      if (v) {
        v->playing = false;
        v->position = 0;
      }
      return 1;
    }
    case 0x58: {
      auto *v = voice(p, c->rcx);
      if (v)
        v->volume = c->xmm[1].f[0];
      return 1;
    }
    case 0x60: {
      auto *v = voice(p, c->rcx);
      c->xmm[0].f[0] = v ? v->volume : 0;
      return 1;
    }
    case 0x68: {
      auto *v = voice(p, c->rcx);
      float ratio = c->xmm[1].f[0];
      if (v) {
        if (!std::isfinite(ratio) || ratio <= 0 || ratio > 4)
          throw std::runtime_error("Invalid source voice frequency ratio");
        v->frequency = ratio;
      }
      return 1;
    }
    case 0x70: {
      auto *v = voice(p, c->rcx);
      if (v) {
        v->pan = std::clamp(c->xmm[1].f[0], 0.0f, 1.0f);
        v->pan_set = true;
      }
      return 1;
    }
    case 0x78:
      p.master_volume = c->xmm[0].f[0];
      return 1;
    case 0x80: {
      unsigned bus = uint32_t(c->rcx);
      if (bus >= p.bus_volume.size())
        throw std::runtime_error("Invalid audio bus");
      p.bus_volume[bus] = c->xmm[1].f[0];
      return 1;
    }
    case 0x88: {
      auto *v = voice(p, c->rcx);
      c->rax = v && v->playing;
      return 1;
    }
    case 0x90:
    case 0x98:
      c->rax = p.audio != 0;
      return 1;
    default:
      return 0;
    }
  } catch (const std::exception &e) {
    std::fprintf(stderr, "Native platform callback +%#zx failed: %s\n", offset,
                 e.what());
    std::exit(3);
  }
}
