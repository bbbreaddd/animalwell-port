#pragma once
#include "animalwell/geometry_emit.h"
#include <cstdint>
namespace animalwell {
// 0x14001a2b0. Valid rotations are 0..3; emitter preconditions apply.
void* graphics_integer_quad(AwGeometryState*,std::int32_t x,std::int32_t y,std::int32_t width,std::int32_t height,
    std::int32_t u,std::int32_t v,std::int32_t du,std::int32_t dv,std::uint8_t rotation);
}
