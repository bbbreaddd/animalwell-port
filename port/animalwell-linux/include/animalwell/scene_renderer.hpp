#pragma once
#include <cstdint>

namespace animalwell {
struct SceneLightRange {
    std::uint32_t start;
    std::uint32_t count;
};

struct SceneGpu {
    void* user;
    void (*clear_target)(void*, std::uintptr_t);
    void (*bind_target)(void*, std::uintptr_t);
    void (*bind_pipeline)(void*, std::uintptr_t);
    void (*set_state)(void*, std::uint32_t);
    void (*bind_texture)(void*, std::uint32_t, std::uintptr_t, std::uint32_t);
    void (*bind_constants)(void*, std::uint32_t, std::uintptr_t);
    void (*draw_fullscreen)(void*);
    void (*draw_range)(void*, std::uint32_t, std::uint32_t);
    void (*viewport)(void*, float, float, float, float);
    std::int32_t (*bin_count)(void*, std::uint32_t);
    std::uint32_t (*bin_start)(void*, std::uint32_t);
    std::uintptr_t (*render_original)(void*, void*, std::uint32_t, std::uint32_t,
                                      const SceneLightRange*, std::uintptr_t, std::uint8_t);
    void (*bloom)(void*, const void*, std::uintptr_t, std::int32_t);
};

}
