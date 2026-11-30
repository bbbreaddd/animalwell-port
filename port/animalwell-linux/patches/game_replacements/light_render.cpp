#include "animalwell/light_render.hpp"
#include "animalwell/radial_geometry.hpp"
#include "animalwell/render_state.h"
#include "animalwell/shadow_geometry.hpp"
#include <bit>

namespace animalwell {
namespace {
struct Context { AwGeometryState& geometry; const std::byte* scene; };
void attribute(void* user,std::uint32_t value) {
    aw_render_attribute_set(&static_cast<Context*>(user)->geometry,std::bit_cast<std::int32_t>(value));
}
void ellipse(void* user,std::int32_t x,std::int32_t y,std::int32_t rx,std::int32_t ry) {
    emit_radial_geometry(&static_cast<Context*>(user)->geometry,x,y,rx,ry);
}
std::uint16_t room(void* user) { return light_current_room(static_cast<Context*>(user)->geometry); }
std::uint16_t flags(void* user,std::uint16_t packed,std::int32_t x,std::int32_t y,std::uint16_t mask) {
    const auto& state=*static_cast<Context*>(user);
    return light_masked_tile_flags({&state.geometry,state.scene},
        {static_cast<std::uint8_t>(packed),static_cast<std::uint8_t>(packed>>8)},x,y,mask);
}
void occlude(void* user,LightInt2 light,LightInt2 origin,LightInt2 size,std::int32_t distance) {
    build_shadow_geometry(static_cast<Context*>(user)->geometry,light,origin,size,distance);
}
std::int32_t count(void* user) { return light_object_count(static_cast<Context*>(user)->scene); }
const LightOccluder* object(void* user,std::int32_t index) {
    return light_object(static_cast<Context*>(user)->scene,index);
}
bool contains(void*,LightFloat2 point,LightFloat2 origin,LightFloat2 size) {
    return light_point_in_rectangle(point,origin,size);
}
}
void render_light_geometry(AwGeometryState& geometry,const void* scene,const QueuedLight& light) {
    Context context{geometry,static_cast<const std::byte*>(scene)};
    const LightGeometryCallbacks cb{&context,attribute,ellipse,room,flags,occlude,count,object,contains};
    build_light_geometry(cb,light);
}
}
