#include "animalwell/light_environment.hpp"
#include "animalwell/atlas.h"
#include <algorithm>
#include <bit>
#include <cstring>

namespace animalwell {
namespace {
template<class T> T read(const void* base,std::ptrdiff_t offset) {
    T value;
    std::memcpy(&value,static_cast<const std::byte*>(base)+offset,sizeof(value));
    return value;
}
std::ptrdiff_t overlay_offset(std::int32_t x,std::int32_t y) {
    return 0x89d568+(std::clamp(y,0,21)*40+std::clamp(x,0,39))*2;
}
}

std::uint16_t light_current_room(const AwGeometryState& state) noexcept {
    return read<std::uint16_t>(&state,0x89ff68);
}

std::int32_t light_active_world(const AwGeometryState& state) noexcept {
    return read<std::int32_t>(&state,0x89d064);
}

const Tile& light_room_tile(const AwGeometryState& state,RoomCoordinate room,
    std::int32_t x,std::int32_t y,std::int32_t layer) noexcept {
    const auto* bytes=reinterpret_cast<const std::byte*>(&state);
    const auto* map=reinterpret_cast<const RoomMap*>(bytes+0x2d0+
        static_cast<std::ptrdiff_t>(light_active_world(state))*0x1b8f84);
    return room_tile(*map,missing_room(),room,x,y,layer);
}

std::uint16_t light_room_overlay(const AwGeometryState& state,std::int32_t x,
    std::int32_t y,std::uint16_t mask) noexcept {
    return read<std::uint16_t>(&state,overlay_offset(x,y))&mask;
}

std::int32_t light_object_count(const void* scene) noexcept {
    return read<std::int32_t>(scene,0x7aff0);
}

const LightOccluder* light_object(const void* scene,std::int32_t index) noexcept {
    static_assert(sizeof(LightOccluder)==28);
    return reinterpret_cast<const LightOccluder*>(static_cast<const std::byte*>(scene)+
        0x7aff4+static_cast<std::ptrdiff_t>(index)*28);
}

std::uint16_t light_tile_flags(const LightEnvironment& environment,RoomCoordinate room,
    std::int32_t x,std::int32_t y,std::int32_t layer) noexcept {
    const auto& state=*environment.geometry;
    const auto tile_id=light_room_tile(state,room,x,y,layer).id;
    const auto* atlas=read<const AwSpriteAtlasEntry*>(&state,0x89d068);
    std::uint16_t flags=aw_atlas_entry(atlas,tile_id)->flags;
    if (layer!=0) return flags;
    std::uint16_t packed_room;
    std::memcpy(&packed_room,&room,sizeof(packed_room));
    if (packed_room==light_current_room(state)) flags|=light_room_overlay(state,x,y,0xffff);
    if ((static_cast<std::uint32_t>(light_active_world(state))&3)!=0) return flags;
    const auto absolute_x=static_cast<std::uint32_t>(x)+
        static_cast<std::uint32_t>(std::bit_cast<std::int8_t>(room.x))*40u;
    const auto absolute_y=static_cast<std::uint32_t>(y)+
        static_cast<std::uint32_t>(std::bit_cast<std::int8_t>(room.y))*22u;
    const auto linear=absolute_x+absolute_y*800u;
    const auto byte_index=std::bit_cast<std::int32_t>(linear)/8;
    const auto slot=read<std::uint8_t>(environment.scene,0x40c);
    const auto bits=read<std::uint8_t>(environment.scene,
        0x1a486+static_cast<std::ptrdiff_t>(slot)*0x27010+byte_index);
    if (bits&(1u<<(linear&7))) return 0x10;
    return flags;
}

std::uint16_t light_masked_tile_flags(const LightEnvironment& environment,RoomCoordinate room,
    std::int32_t x,std::int32_t y,std::uint16_t mask) noexcept {
    return light_tile_flags(environment,room,x,y,0)&mask;
}
}
