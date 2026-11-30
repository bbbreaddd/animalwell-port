#include "animalwell/radial_geometry.hpp"
#include <climits>
#include <cmath>

namespace animalwell {
namespace {
std::int32_t coordinate(float value) {
    if (!(value>=-2147483648.0f && value<2147483648.0f)) return INT_MIN;
    return static_cast<std::int32_t>(value);
}
}
void* emit_radial_geometry(AwGeometryState* state,std::int32_t x,std::int32_t y,
                          std::int32_t radius_x,std::int32_t radius_y) {
    const auto* tables=aw_geometry_quad_tables(state);
    const auto bin=tables->bins[tables->bin_index];
    const auto attribute=tables->attributes[tables->attribute_index];
    const float center_x=static_cast<float>(x)+0.5f;
    const float center_y=static_cast<float>(y)+0.5f;
    const float rx=static_cast<float>(radius_x),ry=static_cast<float>(radius_y);
    float previous_x=center_x+rx,previous_y=center_y;
    float cosine_x=0.96592581272125244140625f*rx;
    float sine_y=0.258819043636322021484375f*ry;
    constexpr float step=0.261799395084381103515625f;
    float angle=step;
    float offset[4];
    aw_geometry_rounded_offset(state,offset);
    auto* output=static_cast<unsigned char*>(aw_geometry_alloc(state,bin,0x900,72));
    if (!output) return nullptr;
    for (unsigned triangle=0;triangle<24;++triangle) {
        const float next_x=cosine_x+center_x,next_y=sine_y+center_y;
        aw_geometry_write_triangle(offset,output+triangle*0x60,x,y,
            coordinate(previous_x),coordinate(previous_y),coordinate(next_x),coordinate(next_y),attribute);
        angle+=step;
        cosine_x=std::cos(angle)*rx;
        sine_y=std::sin(angle)*ry;
        previous_x=next_x;previous_y=next_y;
    }
    return output;
}
void* emit_radial_geometry(AwGeometryState* state,float x,float y,std::int32_t radius) {
    return emit_radial_geometry(state,coordinate(x),coordinate(y),radius,radius);
}

}
