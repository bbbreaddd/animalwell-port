#pragma once
#include "animalwell/light_queue.hpp"
#include <array>
#include <cstddef>
#include <cstdint>

namespace animalwell {
struct LightInt2 { std::int32_t x,y; };
struct LightFloat2 { float x,y; };
struct LightOccluder {
    LightFloat2 position;
    LightInt2 size;
    std::array<std::byte,8> unknown;
    std::uint8_t flags;
};
static_assert(offsetof(LightOccluder,flags)==24);

// Dependency boundaries of original 0x140052100. Inputs and object records must
// remain stable during callbacks; object indices are one-based. Drawing callbacks
// consume commands synchronously. Helper internals remain separate recovery work.
struct LightGeometryCallbacks {
    void* user;
    void (*attribute)(void*,std::uint32_t);
    void (*ellipse)(void*,std::int32_t,std::int32_t,std::int32_t,std::int32_t);
    std::uint16_t (*room)(void*);
    std::uint16_t (*tile_flags)(void*,std::uint16_t,std::int32_t,std::int32_t,std::uint16_t);
    void (*occlude)(void*,LightInt2,LightInt2,LightInt2,std::int32_t);
    std::int32_t (*object_count)(void*);
    const LightOccluder* (*object)(void*,std::int32_t);
    bool (*contains)(void*,LightFloat2,LightFloat2,LightFloat2);
};

// Original 0x140052100–0x140052406. Emits two colored radial shapes, tile and
// eligible-object occlusion commands; leaves the current attribute opaque black.
// Does not preserve GPU/geometry state or implement the dependency helpers.
void build_light_geometry(const LightGeometryCallbacks&,const QueuedLight&);
}
