#include "animalwell/room_tiles.hpp"

#include <algorithm>

namespace animalwell {
namespace {

template <typename Map, typename MissingRoom>
auto& lookup(Map& map, MissingRoom& missing_room, RoomCoordinate coordinate,
             std::int32_t x, std::int32_t y, std::int32_t layer) noexcept {
    auto* room = &missing_room;
    if (coordinate.x < room_columns && coordinate.y < room_rows) {
        const auto index = map.room_index[coordinate.y][coordinate.x];
        if (index >= 0) {
            room = &map.rooms[index];
        }
    }

    const auto column = std::clamp(x, std::int32_t{0}, std::int32_t{tile_columns - 1});
    const auto row = std::clamp(y, std::int32_t{0}, std::int32_t{tile_rows - 1});
    return room->tiles[layer][row][column];
}

} // namespace

Tile& room_tile(RoomMap& map, Room& missing_room, RoomCoordinate room,
                std::int32_t x, std::int32_t y, std::int32_t layer) noexcept {
    return lookup(map, missing_room, room, x, y, layer);
}

const Tile& room_tile(const RoomMap& map, const Room& missing_room, RoomCoordinate room,
                      std::int32_t x, std::int32_t y, std::int32_t layer) noexcept {
    return lookup(map, missing_room, room, x, y, layer);
}

Room& missing_room() noexcept {
    static Room room = make_missing_room();
    return room;
}

Room make_missing_room() noexcept {
    Room room{};
    room.water_level = 180;
    return room;
}

} // namespace animalwell
