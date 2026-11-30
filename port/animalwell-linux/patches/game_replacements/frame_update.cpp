#include "animalwell/frame_update.hpp"
#include "frame_rcp.hpp"
#include <bit>
#include <cstddef>
#include <cstring>
#if defined(__i386__) || defined(__x86_64__)
#include <xmmintrin.h>
#endif

namespace animalwell {
namespace {
constexpr std::size_t ordinary_count = 0x3e58c8, priority_count = 0x3e59cc;
template <class T> T load(const void *scene, std::size_t offset) noexcept {
  T value;
  std::memcpy(&value, static_cast<const std::byte *>(scene) + offset,
              sizeof(value));
  return value;
}
template <class T>
void store(void *scene, std::size_t offset, T value) noexcept {
  std::memcpy(static_cast<std::byte *>(scene) + offset, &value, sizeof(value));
}
} // namespace
std::uint32_t pack_frame_lights(void *scene, const void *queue_scene) noexcept {
  std::uint32_t used = 0;
  for (const auto queue : {priority_count, ordinary_count}) {
    std::int32_t index = 0;
    while (used < 16 && index < load<std::int32_t>(queue_scene, queue)) {
      const auto light =
          load<QueuedLight>(queue_scene, queue + 4 + std::size_t(index) * 16);
      const auto position = 0x248400 + std::size_t(used) * 16;
      store(scene, position, static_cast<float>(light.x));
      store(scene, position + 4, static_cast<float>(light.y));
      const auto radius =
          std::bit_cast<std::int32_t>(std::uint32_t(light.radius) * 8u + 8u);
      store(scene, position + 8, static_cast<float>(radius));
      for (unsigned channel = 0; channel < 4; ++channel)
        store(scene, 0x248500 + std::size_t(used) * 16 + channel * 4,
              static_cast<float>((light.color >> (channel * 8)) & 255u) *
                  (1.0f / 255.0f));
      ++used;
      ++index;
    }
  }
  store(scene, 0x24869c, used);
  std::memset(static_cast<std::byte *>(scene) + 0x248400 + used * 16, 0,
              (16 - used) * 16);
  return used;
}
void build_frame_light_ranges(const FrameLightCallbacks &c, void *scene,
                              FrameLightRanges &ranges) {
  c.select_bin(c.user, 35);
  std::uint32_t used = 0;
  for (const auto queue : {priority_count, ordinary_count}) {
    std::int32_t index = 0;
    while (used < 16 && index < load<std::int32_t>(scene, queue)) {
      ranges[used].start = c.bin_count(c.user, 35);
      c.render_light(c.user, static_cast<const std::byte *>(scene) + queue + 4 +
                                 std::size_t(index) * 16);
      ranges[used].count = c.bin_count(c.user, 35) - ranges[used].start;
      ++used;
      ++index;
    }
  }
}
std::array<float, 4>
frame_reciprocal_estimate_reference(float width, float height) noexcept {
  const float w = detail::frame_reference_rcp(width),
              h = detail::frame_reference_rcp(height);
  return {w, h, w, h};
}
#if defined(__i386__) || defined(__x86_64__)
std::array<float, 4> frame_reciprocal_estimate_x86(float width,
                                                   float height) noexcept {
  std::array<float, 4> value;
  _mm_storeu_ps(value.data(),
                _mm_rcp_ps(_mm_setr_ps(width, height, width, height)));
  return value;
}
#endif
std::uint8_t update_frame_atlas(const FrameAtlasCallbacks &c, void *scene,
                                std::array<std::uint32_t, 4> &scratch) {
  const auto *rectangle = c.sprite_rectangle(c.user, 0x163);
  const auto texture = load<const void *>(scene, 0x248720);
  const float width = static_cast<float>(load<std::uint16_t>(texture, 0));
  const float height = static_cast<float>(load<std::uint16_t>(texture, 2));
  const auto estimate = c.reciprocal_estimate(width, height);
  // The original reads the complete rectangle before storing any output.
  std::array<std::int16_t, 4> rect;
  std::memcpy(rect.data(), rectangle, sizeof(rect));
  for (unsigned i = 0; i < 4; ++i) {
    const float value = static_cast<float>(rect[i]);
    const float product = value * estimate[i];
    const float residual = value - (i % 2 ? height : width) * product;
    store(scene, 0x248650 + i * 4, residual * estimate[i] + product);
  }
  const auto *current = c.current_scene(c.user);
  const auto mode = load<std::int32_t>(current, 0x9360c) <= 0 ||
                    load<std::int32_t>(scene, 0x83584) < 2;
  auto upload = [&](const void *dimensions, std::size_t buffer_offset) {
    scratch[0] = load<std::uint16_t>(dimensions, 0);
    scratch[1] = load<std::uint16_t>(dimensions, 2);
    auto *gpu = c.gpu_context(c.user);
    c.upload_buffer(c.user, gpu, load<std::uintptr_t>(scene, buffer_offset),
                    scratch.data(), 16);
  };
  // RCX still contains the first texture pointer from the atlas calculation.
  upload(texture, 0x248728);
  for (unsigned i = 0; i < 4; ++i)
    upload(load<const void *>(scene, 0x248748 + i * 8), 0x248768 + i * 8);
  if (const auto optional = load<const void *>(scene, 0x248788))
    upload(optional, 0x248790);
  return static_cast<std::uint8_t>(mode);
}
void dispatch_updated_frame(const FrameDispatchCallbacks &c, void *scene,
                            std::uint8_t scene_mode,
                            std::int8_t background_index,
                            FrameLightRanges &ranges) {
  if (load<std::uint8_t>(scene, 0x3e5af4) & 0x10) {
    float time = load<float>(scene, 0x248690);
    const float phase = static_cast<float>(static_cast<double>(time) * 0.3);
    for (std::int32_t outer = 0; outer < 7; ++outer) {
      const float x = static_cast<float>(outer) * 57.0f;
      const float height =
          c.sine(c.user, time + static_cast<float>(outer)) * 20.0f + 100.0f;
      const double depth_phase = static_cast<double>(outer) * 0.2;
      for (std::int32_t inner = 0; inner < 3; ++inner) {
        const float sway =
            c.sine(c.user,
                   static_cast<float>(outer * 46 + inner * 23) + phase) *
            30.0f;
        const float unwrapped =
            (static_cast<float>(inner) * 45.0f +
             static_cast<float>(outer * 74) + sway) -
            load<float>(c.current_scene(c.user), 0x93664) * time;
        const float y =
            (unwrapped >= 0.0f
                 ? c.remainder(c.user, unwrapped, 280.0f)
                 : 280.0f - c.remainder(c.user, -unwrapped, 280.0f)) -
            50.0f;
        time += static_cast<float>(inner);
        const auto depth =
            c.cosine(c.user, static_cast<double>(time) + depth_phase);
        const auto at = 0x2482a0 + std::size_t(outer * 3 + inner) * 16;
        store(scene, at, x);
        store(scene, at + 4, y);
        store(scene, at + 8,
              static_cast<float>(depth * 20.0 + static_cast<double>(height)));
        store(scene, at + 12, 18.0f);
        if (inner != 2)
          time = load<float>(scene, 0x248690);
      }
      if (outer != 6)
        time = load<float>(scene, 0x248690);
    }
  }
  auto *current = c.current_scene(c.user);
  const auto secondary = load<std::uint8_t>(current, 0x93608) == 0 &&
                         (load<std::uint8_t>(current, 0xa84b4) & 1) == 0;
  const auto effects = load<std::uint8_t>(current, 0x75459);
  const auto texture =
      c.background(c.user, static_cast<std::int32_t>(background_index));
  current = c.current_scene(c.user);
  const FrameInputs inputs{
      scene_mode,
      secondary,
      load<std::uint8_t>(current, 0xa845c),
      static_cast<std::uint8_t>(load<std::uint8_t>(current, 0x75448) & 1),
      reinterpret_cast<std::uintptr_t>(ranges.data()),
      texture,
      effects};
  c.render(c.user, static_cast<std::byte *>(scene) + 0x248120, inputs);
}
void update_frame(const FrameUpdateCallbacks &c, void *initial_scene,
                  std::uint8_t *inverted_state, FrameLightRanges &scratch) {
  std::array<std::uint32_t, 4> words;
  std::memcpy(words.data(), scratch.data(), sizeof(words));
  auto prelude =
      frame_update_prelude(c.state, initial_scene, inverted_state, words);
  update_frame_uniforms(c.uniforms, prelude.scene, prelude.palette,
                        prelude.room);
  pack_frame_lights(prelude.scene, c.state.current_scene(c.state.user));
  const auto mode = update_frame_atlas(c.atlas, prelude.scene, prelude.scratch);
  std::memcpy(scratch.data(), prelude.scratch.data(), sizeof(prelude.scratch));
  build_frame_light_ranges(c.lights, prelude.scene, scratch);
  dispatch_updated_frame(
      c.dispatch, prelude.scene, mode,
      std::bit_cast<std::int8_t>(static_cast<std::uint8_t>(prelude.backdrop)),
      scratch);
  frame_update_cleanup(c.state, prelude.scene, inverted_state);
}
} // namespace animalwell
