#pragma once
#include "animalwell/frame_renderer.hpp"
#include "animalwell/frame_uniforms.hpp"
#include "animalwell/frame_update_state.hpp"
#include "animalwell/light_queue.hpp"
#include <array>
#include <cstdint>

namespace animalwell {
struct FrameLightRange {
  std::uint32_t start, count;
};
using FrameLightRanges = std::array<FrameLightRange, 16>;

// External geometry boundaries used by the light-range stage of 0x140060a00.
// render_light receives the original live 16-byte queue record, synchronously.
// Callbacks may change queue counts/records; the loop reloads counts after each
// light exactly as the original does. They must retain the scene allocation.
struct FrameLightCallbacks {
  void *user;
  void (*select_bin)(void *, std::uint32_t);
  std::uint32_t (*bin_count)(void *, std::uint32_t);
  void (*render_light)(void *, const void *queue_record);
};

// Bounded stages, not the complete mixed gameplay/frame orchestrator. The scene
// allocation must cover byte 0x3e5ad0. Priority lights precede ordinary lights;
// at most 16 are consumed. Counts <=0 select no records. Radius math wraps at
// 32 bits. Packing retains position.w and unused colors, clears unused complete
// position vectors, and stores the packed count at scene+0x24869c.
// Original instruction span: 0x14006148a..0x14006170c (end exclusive).
std::uint32_t pack_frame_lights(void *scene, const void *queue_scene) noexcept;

// Original instruction span: 0x1400618aa..0x140061996. The caller supplies the
// existing range scratch; entries beyond the last selected light are retained.
// Counts subtract with uint32 wrapping. This stage always selects bin 35.
void build_frame_light_ranges(const FrameLightCallbacks &, void *scene,
                              FrameLightRanges &);

struct FrameAtlasCallbacks {
  void *user;
  void *(*current_scene)(void *);
  const std::int16_t *(*sprite_rectangle)(void *, std::uint16_t);
  // Pure implementation of the machine's four-lane reciprocal estimate:
  // input lanes are width,height,width,height. The portable reference is
  // available below.
  std::array<float, 4> (*reciprocal_estimate)(float width, float height);
  void *(*gpu_context)(void *);
  void (*upload_buffer)(void *, void *gpu, std::uintptr_t, const void *,
                        std::uint32_t);
};
// Original 0x14006170c..0x1400618aa. Writes atlas rectangle at scene+0x248650,
// uploads five required texture sizes and an optional sixth, and returns the
// scene mode byte. All texture pointers must address at least two uint16s.
// scratch[2..3] retain the caller's previous stack bytes and are uploaded too.
std::uint8_t update_frame_atlas(const FrameAtlasCallbacks &, void *scene,
                                std::array<std::uint32_t, 4> &scratch);
// Portable Intel reference estimate; see docs/frame-reciprocal.md.
std::array<float, 4> frame_reciprocal_estimate_reference(float width,
                                                         float height) noexcept;
#if defined(__i386__) || defined(__x86_64__)
std::array<float, 4> frame_reciprocal_estimate_x86(float width,
                                                   float height) noexcept;
#endif

struct FrameDispatchCallbacks {
  void *user;
  void *(*current_scene)(void *);
  float (*sine)(void *, float);
  float (*remainder)(void *, float, float);
  double (*cosine)(void *, double);
  std::uintptr_t (*background)(void *, std::int32_t);
  void (*render)(void *, void *renderer, const FrameInputs &);
};
// Original 0x140061996..0x140061bdc: optional 21 animated cylinder uniforms and
// final frame call. mode/background are the live stack bytes produced earlier
// by the caller; background is sign extended. Helper algorithms stay external.
// The scene allocation must cover 0x3e5af5. Ranges are synchronous call
// scratch.
void dispatch_updated_frame(const FrameDispatchCallbacks &, void *scene,
                            std::uint8_t scene_mode,
                            std::int8_t background_index, FrameLightRanges &);

struct FrameUpdateCallbacks {
  FrameUpdateStateCallbacks state;
  FrameUniformCallbacks uniforms;
  FrameAtlasCallbacks atlas;
  FrameLightCallbacks lights;
  FrameDispatchCallbacks dispatch;
};
// Complete source composition of original 0x140060a00. The explicit scratch
// carries original stack provenance for unused upload words/ranges. All five
// callback groups must share one current-scene root and synchronous
// dependencies. Helper internals, GPU work and gameplay algorithms remain
// external boundaries.
void update_frame(const FrameUpdateCallbacks &, void *initial_scene,
                  std::uint8_t *inverted_state, FrameLightRanges &scratch);
} // namespace animalwell
