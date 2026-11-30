#include "animalwell/light_geometry.hpp"
#include <algorithm>
#include <bit>
#include <climits>

namespace animalwell {
namespace {
std::int32_t wrapped(std::uint32_t value) { return std::bit_cast<std::int32_t>(value); }
std::int32_t truncate_position(float value) {
    if (!(value>=-2147483648.0f && value<2147483648.0f)) return INT_MIN;
    return static_cast<std::int32_t>(value);
}
}

void build_light_geometry(const LightGeometryCallbacks& cb,const QueuedLight& light) {
    const auto radius=static_cast<std::uint32_t>(light.radius);
    const auto inner=wrapped(radius*8u-3u),outer=wrapped(radius*8u+5u);
    const float red=static_cast<float>(light.color&255)*0.699999988079071044921875f;
    const float green=static_cast<float>((light.color>>8)&255)*0.699999988079071044921875f;
    const float blue=static_cast<float>((light.color>>16)&255)*0.699999988079071044921875f;
    const auto color=(static_cast<std::uint32_t>(static_cast<double>(red)*0.5)&255)|
        ((static_cast<std::uint32_t>(static_cast<double>(green)*0.7)&255)<<8)|
        ((static_cast<std::uint32_t>(blue)&255)<<16)|(light.color&0xff000000u);
    cb.attribute(cb.user,color);
    cb.ellipse(cb.user,light.x,light.y,outer,outer);
    cb.attribute(cb.user,light.color);
    cb.ellipse(cb.user,light.x,light.y,inner,inner);
    cb.attribute(cb.user,0xff000000u);
    const auto left=std::max(wrapped(static_cast<std::uint32_t>(std::clamp(light.x/8,0,39))-radius),0);
    const auto top=std::max(wrapped(static_cast<std::uint32_t>(std::clamp(light.y/8,0,21))-radius),0);
    const auto right=std::min(wrapped(static_cast<std::uint32_t>(left)+radius*2u),39);
    const auto bottom=std::min(wrapped(static_cast<std::uint32_t>(top)+radius*2u),21);
    const auto room=cb.room(cb.user);
    const LightInt2 position{light.x,light.y};
    for (std::int32_t x=left;x<=right;++x) for (std::int32_t y=top;y<=bottom;++y) {
        if (cb.tile_flags(cb.user,room,x,y,0x140))
            cb.occlude(cb.user,position,{x*8,y*8},{8,8},inner);
    }
    const auto count=cb.object_count(cb.user);
    const LightFloat2 point{static_cast<float>(light.x),static_cast<float>(light.y)};
    for (std::int64_t index=1;index<=count;++index) {
        const auto* object=cb.object(cb.user,static_cast<std::int32_t>(index));
        if ((object->flags&5)!=4) continue;
        const auto origin=object->position;
        const auto size=object->size;
        if (cb.contains(cb.user,point,origin,{static_cast<float>(size.x),static_cast<float>(size.y)})) {
            cb.ellipse(cb.user,light.x,light.y,outer,outer);
            return;
        }
        cb.occlude(cb.user,position,{truncate_position(origin.x),truncate_position(origin.y)},size,inner);
    }
}
}
