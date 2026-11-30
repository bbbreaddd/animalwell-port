#include "animalwell/graphics_wrappers.hpp"
namespace animalwell {
void* graphics_integer_quad(AwGeometryState* state,std::int32_t x,std::int32_t y,std::int32_t width,std::int32_t height,
    std::int32_t u,std::int32_t v,std::int32_t du,std::int32_t dv,std::uint8_t rotation) {
    return aw_geometry_emit_rotated(state,static_cast<float>(x),static_cast<float>(y),static_cast<float>(width),
        static_cast<float>(height),static_cast<float>(u),static_cast<float>(v),static_cast<float>(du),static_cast<float>(dv),rotation);
}
}
