#pragma once
#include "animalwell/light_geometry.hpp"
#include "animalwell/room_tiles.hpp"

namespace animalwell {
struct LightEnvironment {
    const AwGeometryState* geometry;
    const std::byte* scene;
};

// Original current-room/world getters, 0x140017a50 / 0x140017b40.
std::uint16_t light_current_room(const AwGeometryState&) noexcept;
std::int32_t light_active_world(const AwGeometryState&) noexcept;
// Original 0x14001a160: active-world room lookup, retaining tile clamping and
// fallback-room behavior. Active world must be 0..4 and layer 0 or 1.
const Tile& light_room_tile(const AwGeometryState&,RoomCoordinate,
    std::int32_t x,std::int32_t y,std::int32_t layer) noexcept;
// Original 0x14001a7a0: clamped 40x22 room-local overlay AND mask.
std::uint16_t light_room_overlay(const AwGeometryState&,std::int32_t x,
    std::int32_t y,std::uint16_t mask) noexcept;
// Original 0x140066480 / 0x140066460. The scene pointer is the independent
// scene context, not the geometry root. Live objects use one-based indices and
// 28-byte records. Caller must provide the required scene/object storage.
std::int32_t light_object_count(const void* scene) noexcept;
const LightOccluder* light_object(const void* scene,std::int32_t index) noexcept;

// Original 0x140065780 and its masked wrapper 0x140065970. Atlas storage must
// cover referenced tile IDs. The scene context must include the selected saved
// world slot and the computed bit-address; no original bounds checks exist.
// Only the low sixteen flag bits are part of these portable return values.
std::uint16_t light_tile_flags(const LightEnvironment&,RoomCoordinate,
    std::int32_t x,std::int32_t y,std::int32_t layer) noexcept;
std::uint16_t light_masked_tile_flags(const LightEnvironment&,RoomCoordinate,
    std::int32_t x,std::int32_t y,std::uint16_t mask) noexcept;
}
