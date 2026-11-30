#pragma once
#include <cstdint>

namespace animalwell {
struct FrameUniformCallbacks {
  void *user;
  // Read the current scene root without changing it. The original rereads
  // its global at three separate points; the destination scene stays fixed.
  void *(*current_scene)(void *);
  std::uint8_t (*save_predicate)(void *, const void *save_slot,
                                 const void *position);
  std::int32_t (*flag)(void *);
  // Original entries 0x140074630 / 620 / 610 / 600, in index order.
  float (*scalar)(void *, std::uint32_t index);
  std::uint8_t (*waterline)(void *, std::uint32_t room);
  void (*drawable_size)(void *, std::int32_t out[2]);
  float (*time_transform)(void *, float value, float period);
};

// Original contiguous stage 0x140060fe7–0x14006148a of frame update. Palette
// holds nine uint32 words; words 0..3 are packed RGBA while words 4..8 retain
// their original float bit patterns. Scene/current-scene storage must extend
// through +0x2486e7 and save-slot pointers must be valid. `room` is the live
// EBP input forwarded to the waterline helper. Callbacks may change the current
// scene root; explicit scene reads and already captured roots remain distinct.
void update_frame_uniforms(const FrameUniformCallbacks &, void *scene,
                           const std::uint32_t *palette, std::uint32_t room);
} // namespace animalwell
