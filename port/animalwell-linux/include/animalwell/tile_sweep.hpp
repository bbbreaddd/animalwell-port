#pragma once
#include "animalwell/room_tiles.hpp"
#include "animalwell/segment_rectangle.hpp"
#include <cstdint>

namespace animalwell {
struct TileSweepCell {
  std::int32_t x, y;
};
struct TileSweepRectangle {
  std::int16_t x, y, width, height;
};
static_assert(sizeof(TileSweepCell) == 8);
static_assert(sizeof(TileSweepRectangle) == 8);
struct TileSweepCallbacks {
  void *user;
  std::uint16_t (*tile_flags)(void *, RoomCoordinate, std::int32_t x,
                              std::int32_t y, std::int32_t layer);
  TileSweepRectangle (*endpoint_rectangle)(void *, std::int32_t x,
                                           std::int32_t y);
};
// Walk a clamped 40x22 grid of eight-pixel tiles. Flagged intermediate cells
// use their 8x8 bounds; a flagged endpoint uses its stored rectangle. The hit
// cell is written before testing the exact rectangle, including a miss.
std::uint8_t sweep_tiles(const TileSweepCallbacks &, RoomCoordinate,
                         SegmentPoint start, SegmentPoint end,
                         std::uint16_t mask, SegmentPoint *intersection,
                         TileSweepCell *hit_cell);
} // namespace animalwell
