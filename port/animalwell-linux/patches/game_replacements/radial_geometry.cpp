#include "animalwell/radial_geometry.hpp"
#include <climits>
#include <cmath>
#include <cfenv>

namespace animalwell {
namespace {
std::int32_t coordinate(float value) {
    if (!(value>=-2147483648.0f && value<2147483648.0f)) return INT_MIN;
    return static_cast<std::int32_t>(value);
}
// Exact scalar-CRT float results for the original repeated float angle
// increment, not angles recomputed as step*i. The first pair is loaded from
// original constants. Verified against all 48 original result bits; fixed
// coefficients also avoid making visible geometry depend on the host libm.
constexpr float radial_directions[24][2] = {
    { 0x1.ee8dd4p-1f,  0x1.0907dcp-2f},
    { 0x1.bb67aep-1f,  0x1.000000p-1f},
    { 0x1.6a09e6p-1f,  0x1.6a09e6p-1f},
    { 0x1.fffffep-2f,  0x1.bb67b0p-1f},
    { 0x1.0907dep-2f,  0x1.ee8dd4p-1f},
    { 0x1.4442d2p-24f, 0x1.000000p+0f},
    {-0x1.0907d4p-2f,  0x1.ee8dd6p-1f},
    {-0x1.fffff6p-2f,  0x1.bb67b2p-1f},
    {-0x1.6a09e0p-1f,  0x1.6a09ecp-1f},
    {-0x1.bb67aap-1f,  0x1.000008p-1f},
    {-0x1.ee8dd2p-1f,  0x1.0907f2p-2f},
    {-0x1.000000p+0f,  0x1.a22168p-22f},
    {-0x1.ee8dd8p-1f, -0x1.0907c0p-2f},
    {-0x1.bb67b6p-1f, -0x1.ffffe4p-2f},
    {-0x1.6a09f4p-1f, -0x1.6a09dap-1f},
    {-0x1.00000ap-1f, -0x1.bb67a8p-1f},
    {-0x1.0907f6p-2f, -0x1.ee8dd0p-1f},
    {-0x1.f3321ep-22f,-0x1.000000p+0f},
    { 0x1.0907bap-2f, -0x1.ee8dd8p-1f},
    { 0x1.ffffdep-2f, -0x1.bb67b8p-1f},
    { 0x1.6a09d8p-1f, -0x1.6a09f6p-1f},
    { 0x1.bb67a4p-1f, -0x1.000014p-1f},
    { 0x1.ee8dcep-1f, -0x1.09080cp-2f},
    { 0x1.000000p+0f, -0x1.a22168p-21f}
};
bool valid_offset(float value) {
    return std::isfinite(value) && value >= -2147483648.0f && value < 2147483648.0f;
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
    if (std::fegetround()==FE_TONEAREST) {
        for (unsigned triangle=0;triangle<24;++triangle) {
            const float next_x=radial_directions[triangle][0]*rx+center_x;
            const float next_y=radial_directions[triangle][1]*ry+center_y;
            aw_geometry_write_triangle(offset,output+triangle*0x60,x,y,
                coordinate(previous_x),coordinate(previous_y),coordinate(next_x),coordinate(next_y),attribute);
            previous_x=next_x;previous_y=next_y;
        }
        return output;
    }
    // Keep the existing calculation for a nondefault host rounding mode.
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

bool collapse_zero_radial_geometry(AwGeometryState* state) {
    if (!state || std::fegetround()!=FE_TONEAREST) return false;
    const auto* tables=aw_geometry_quad_tables(state);
    if (tables->bin_index<0 || tables->bin_index>=8 ||
        tables->attribute_index<0 || tables->attribute_index>=8 ||
        tables->offset_index<0 || tables->offset_index>=8 ||
        tables->bins[tables->bin_index]!=34 ||
        tables->attributes[tables->attribute_index]!=0) return false;
    const auto offset=tables->offsets[tables->offset_index];
    if (!valid_offset(offset.x) || !valid_offset(offset.y)) return false;
    const auto count=state->counts[34];
    const auto* tail=state->tails[34];
    if (count>static_cast<unsigned>(INT_MAX)-72u || count%3u!=0 ||
        bool(state->heads[34])!=bool(tail) ||
        (tail && (tail->used_bytes<0 || tail->used_bytes>0x2000 || tail->used_bytes%32!=0)) ||
        (count && !tail) || (!count && tail && tail->used_bytes!=0)) return false;
    // Do not turn the original's exhausted-arena boundary into success solely
    // because the marker is smaller. No changes have occurred on this fallback.
    if (state->allocated_blocks>300u ||
        ((!tail || tail->used_bytes>0x2000-0x900) && state->allocated_blocks>=300u)) return false;
    if (count) return true; // Already logically nonempty; retain all live work.
    auto* output=aw_geometry_alloc(state,34,0x60,3);
    if (!output) return false;
    const float zero_offset[4]={0,0,0,0};
    aw_geometry_write_triangle(zero_offset,output,0,0,0,0,0,0,0);
    return true;
}

}
