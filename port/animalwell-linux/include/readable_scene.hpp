#pragma once
#include "animalwell/scene_renderer.hpp"

struct AwGeometryState;

namespace aw {
struct ReadableSceneState {
    bool compact_last_scene = false;
    bool fluid_reset_pending = false;
};
bool readable_scene_supported(const void* renderer, const AwGeometryState* geometry);
std::uintptr_t render_readable_scene(const animalwell::SceneGpu& gpu,
                                   ReadableSceneState& state,
                                   void* renderer,
                                   std::uint32_t reset,
                                   std::uint32_t update,
                                   const animalwell::SceneLightRange* lights,
                                   std::uintptr_t incoming_texture,
                                   std::uint8_t effects, bool handheld = true,
                                   const AwGeometryState* geometry = nullptr);
}
