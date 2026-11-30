#include "animalwell/tile_sweep.hpp"
#include <algorithm>
#include <limits>

namespace animalwell {
namespace {
std::int32_t tile_coordinate(float value, std::int32_t maximum) noexcept {
  // CVTTPS2DQ returns INT_MIN for unordered and out-of-range values.
  const auto pixel = value >= -0x1p31f && value < 0x1p31f
                         ? static_cast<std::int32_t>(value)
                         : std::numeric_limits<std::int32_t>::min();
  return std::clamp(pixel / 8, 0, maximum);
}
SegmentPoint origin(TileSweepCell cell) noexcept {
  return {static_cast<float>(cell.x * 8), static_cast<float>(cell.y * 8)};
}
} // namespace

std::uint8_t sweep_tiles(const TileSweepCallbacks &callbacks,
                         RoomCoordinate room, SegmentPoint start,
                         SegmentPoint end, std::uint16_t mask,
                         SegmentPoint *intersection, TileSweepCell *hit_cell) {
  TileSweepCell current{tile_coordinate(start.x, 39),
                        tile_coordinate(start.y, 21)};
  const TileSweepCell target{tile_coordinate(end.x, 39),
                             tile_coordinate(end.y, 21)};
  const std::int32_t step_x = current.x < target.x ? 1 : -1;
  const std::int32_t step_y = current.y < target.y ? 1 : -1;
  while (current.x != target.x || current.y != target.y) {
    if (callbacks.tile_flags(callbacks.user, room, current.x, current.y, 0) &
        mask) {
      if (hit_cell)
        *hit_cell = current;
      return segment_rectangle_hit(start, end, origin(current), {8.0f, 8.0f},
                                   intersection);
    }
    if (current.y == target.y) {
      current.x += step_x;
    } else if (current.x == target.x) {
      current.y += step_y;
    } else {
      const TileSweepCell next_x{current.x + step_x, current.y};
      if (segment_rectangle_intersects(start, end, origin(next_x),
                                       {8.0f, 8.0f}))
        current.x = next_x.x;
      else
        current.y += step_y;
    }
  }
  if (!(callbacks.tile_flags(callbacks.user, room, target.x, target.y, 0) &
        mask))
    return 0;
  if (hit_cell)
    *hit_cell = target;
  const auto rectangle =
      callbacks.endpoint_rectangle(callbacks.user, target.x, target.y);
  return segment_rectangle_hit(
      start, end,
      {static_cast<float>(std::int32_t(rectangle.x) * 8),
       static_cast<float>(std::int32_t(rectangle.y) * 8)},
      {static_cast<float>(std::int32_t(rectangle.width) * 8),
       static_cast<float>(std::int32_t(rectangle.height) * 8)},
      intersection);
}
} // namespace animalwell
