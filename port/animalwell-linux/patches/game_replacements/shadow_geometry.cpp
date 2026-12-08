#include "animalwell/shadow_geometry.hpp"
#include <bit>
#include <climits>
#include <cmath>
#include <cfloat>
#if defined(__SSE__)
#include <xmmintrin.h>
#else
#include "shadow_rsqrt.hpp"
#endif

namespace animalwell {
namespace {
std::int32_t wrap(std::uint32_t value) { return std::bit_cast<std::int32_t>(value); }
std::int32_t add(std::int32_t a,std::int32_t b) {
    return wrap(static_cast<std::uint32_t>(a)+static_cast<std::uint32_t>(b));
}
std::int32_t subtract(std::int32_t a,std::int32_t b) {
    return wrap(static_cast<std::uint32_t>(a)-static_cast<std::uint32_t>(b));
}
std::uint32_t magnitude(std::int32_t value) {
    const auto bits=static_cast<std::uint32_t>(value);
    return value<0?0u-bits:bits;
}
std::int32_t truncate(float value) {
    if (!(value>=-2147483648.0f && value<2147483648.0f)) return INT_MIN;
    return static_cast<std::int32_t>(value);
}
float length_estimate(float squared) {
#if defined(__SSE__)
    // Preserve the original fast-sqrt refinement: rounding differences can
    // cross an integer truncation boundary in the projected shadow vertices.
    const float estimate=_mm_cvtss_f32(_mm_rsqrt_ss(_mm_set_ss(squared)));
#else
    const float estimate=detail::shadow_reference_rsqrt(squared);
#endif
    const float product=squared*estimate;
    const float half=-0.5f*product;
    const float second_product=product*estimate;
    const float refined=(second_product+-3.0f)*half;
    return squared<FLT_MIN?0.0f:refined;
}
LightInt2 extrude(LightInt2 light,LightInt2 corner,float distance) {
    float x=static_cast<float>(subtract(corner.x,light.x));
    float y=static_cast<float>(subtract(corner.y,light.y));
    const float length=length_estimate(x*x+y*y);
    if (length!=0.0f) {
        const float scale=1.0f/length;
        x*=scale;y*=scale;
    }
    return {add(light.x,truncate(x*distance)),add(light.y,truncate(y*distance))};
}
}

void build_shadow_geometry(const ShadowGeometryCallbacks& cb,LightInt2 light,
    LightInt2 origin,LightInt2 size,std::int32_t distance) {
    const LightInt2 upper_left=origin;
    const LightInt2 upper_right{add(origin.x,size.x),origin.y};
    const LightInt2 lower_left{origin.x,add(origin.y,size.y)};
    const LightInt2 lower_right{upper_right.x,lower_left.y};
    const float extent=static_cast<float>(distance)*300.0f;
    const auto far_upper_left=extrude(light,upper_left,extent);
    const auto far_upper_right=extrude(light,upper_right,extent);
    const auto far_lower_left=extrude(light,lower_left,extent);
    const auto far_lower_right=extrude(light,lower_right,extent);
    if (magnitude(subtract(light.y,upper_left.y))<magnitude(subtract(light.y,lower_left.y)))
        cb.quad(cb.user,upper_left,upper_right,far_upper_right,far_upper_left);
    else cb.quad(cb.user,lower_left,lower_right,far_lower_right,far_lower_left);
    if (magnitude(subtract(upper_right.x,light.x))<magnitude(subtract(upper_left.x,light.x)))
        cb.quad(cb.user,upper_right,lower_right,far_lower_right,far_upper_right);
    else cb.quad(cb.user,upper_left,lower_left,far_lower_left,far_upper_left);
}
bool light_point_in_rectangle(LightFloat2 point,LightFloat2 origin,LightFloat2 size) noexcept {
    return origin.x<=point.x && origin.y<=point.y &&
        point.x<=size.x+origin.x && point.y<=size.y+origin.y;
}
void* emit_geometry_quad(AwGeometryState& state,LightInt2 a,LightInt2 b,LightInt2 c,LightInt2 d) {
    const auto* tables=aw_geometry_quad_tables(&state);
    const auto bin=tables->bins[tables->bin_index];
    const auto attribute=tables->attributes[tables->attribute_index];
    auto* output=static_cast<unsigned char*>(aw_geometry_alloc(&state,bin,0xc0,6));
    if (!output) return nullptr;
    float offset[4];aw_geometry_rounded_offset(&state,offset);
    aw_geometry_write_triangle(offset,output,a.x,a.y,b.x,b.y,c.x,c.y,attribute);
    aw_geometry_write_triangle(offset,output+0x60,c.x,c.y,d.x,d.y,a.x,a.y,attribute);
    return output;
}
void build_shadow_geometry(AwGeometryState& state,LightInt2 light,LightInt2 origin,
    LightInt2 size,std::int32_t distance) {
    const ShadowGeometryCallbacks cb{&state,[](void* user,LightInt2 a,LightInt2 b,LightInt2 c,LightInt2 d) {
        emit_geometry_quad(*static_cast<AwGeometryState*>(user),a,b,c,d);
    }};
    build_shadow_geometry(cb,light,origin,size,distance);
}
void emit_rectangle(AwGeometryState& s,LightInt2 p,LightInt2 size) {
    const LightInt2 end{add(p.x,size.x),add(p.y,size.y)};
    emit_geometry_quad(s,p,{end.x,p.y},end,{p.x,end.y});
}

void emit_selected_line(AwGeometryState& s,LightInt2 a,LightInt2 b,std::int32_t attribute) {
    const auto* t=aw_geometry_quad_tables(&s);
    aw_geometry_emit_line(&s,a.x,a.y,b.x,b.y,t->bins[t->bin_index],attribute);
}
void emit_selected_line(AwGeometryState& s,LightInt2 a,LightInt2 b) {
    const auto* t=aw_geometry_quad_tables(&s);emit_selected_line(s,a,b,t->attributes[t->attribute_index]);
}
}
