#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace animalwell {

inline constexpr std::size_t room_columns = 20;
inline constexpr std::size_t room_rows = 24;
inline constexpr std::size_t room_capacity = 256;
inline constexpr std::size_t tile_columns = 40;
inline constexpr std::size_t tile_rows = 22;
inline constexpr std::size_t tile_layers = 2;

struct RoomCoordinate {
    std::uint8_t x;
    std::uint8_t y;
};

struct Tile {
    std::uint16_t id;
    std::uint8_t parameter;
    std::uint8_t flags;
};

struct Room {
    RoomCoordinate coordinate;
    std::uint8_t backdrop;
    std::uint8_t water_level;
    std::uint8_t lighting_index;
    std::array<std::uint8_t, 3> reserved;
    std::array<std::array<std::array<Tile, tile_columns>, tile_rows>, tile_layers> tiles;
};

// Runtime layout, distinct from the map asset's on-disk header.
struct RoomMap {
    std::uint16_t room_count;
    std::uint8_t left;
    std::uint8_t right;
    std::array<Room, room_capacity> rooms;
    std::array<std::array<std::int32_t, room_columns>, room_rows> room_index;
};

static_assert(sizeof(RoomCoordinate) == 2);
static_assert(sizeof(Tile) == 4);
static_assert(offsetof(Room, tiles) == 8);
static_assert(sizeof(Room) == 0x1b88);
static_assert(offsetof(RoomMap, left) == 2 && offsetof(RoomMap, right) == 3);
static_assert(offsetof(RoomMap, rooms) == 4);
static_assert(offsetof(RoomMap, room_index) == 0x1b8804);
static_assert(sizeof(RoomMap) == 0x1b8f84);

// F1400029e0: coordinates outside a room clamp to its edge. Invalid room
// coordinates and negative directory entries select the supplied missing room.
// Preconditions: layer is 0 or 1; nonnegative directory entries are below 256.
// room_count is not consulted by the original lookup.
Tile& room_tile(RoomMap& map, Room& missing_room, RoomCoordinate room,
                std::int32_t x, std::int32_t y, std::int32_t layer) noexcept;
const Tile& room_tile(const RoomMap& map, const Room& missing_room, RoomCoordinate room,
                      std::int32_t x, std::int32_t y, std::int32_t layer) noexcept;

Room& missing_room() noexcept;

Room make_missing_room() noexcept;

} // namespace animalwell
