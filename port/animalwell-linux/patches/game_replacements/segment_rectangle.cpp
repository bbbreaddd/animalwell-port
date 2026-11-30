#include "animalwell/segment_rectangle.hpp"
#include <array>
#include <bit>
#include <cstdint>

namespace animalwell {
namespace {
float negate(float value) noexcept {
  return std::bit_cast<float>(std::bit_cast<std::uint32_t>(value) ^
                              0x80000000u);
}
bool unit_interval(float value) noexcept {
  return value >= 0.0f && value <= 1.0f;
}
float distance_squared(SegmentPoint start, SegmentPoint point) noexcept {
  const float dx = start.x - point.x, dy = start.y - point.y;
  return dy * dy + dx * dx;
}
struct EdgeParameters {
  float rectangle_fraction;
  float segment_fraction;
};
struct SegmentEdges {
  float dx, dy, offset_x, offset_y;
  float cross, horizontal_inverse, vertical_inverse;
  SegmentEdges(SegmentPoint start, SegmentPoint end, SegmentPoint origin,
               SegmentPoint size) noexcept
      : dx(end.x - start.x), dy(end.y - start.y), offset_x(start.x - origin.x),
        offset_y(start.y - origin.y), cross(offset_y * dx - dy * offset_x),
        horizontal_inverse(1.0f / (negate(dy) * size.x)),
        vertical_inverse(1.0f / (dx * size.y)) {}
};
} // namespace

std::uint8_t segment_rectangle_sides(SegmentPoint start, SegmentPoint end,
                                     SegmentPoint origin,
                                     SegmentPoint size) noexcept {
  const SegmentEdges edges(start, end, origin, size);
  const float lower_y = start.y - (origin.y + size.y);
  const float right_x = start.x - (size.x + origin.x);
  const std::array<EdgeParameters, 4> parameters{{
      {edges.cross * edges.horizontal_inverse,
       (edges.offset_y * size.x) * edges.horizontal_inverse},
      {(lower_y * edges.dx - edges.dy * edges.offset_x) *
           edges.horizontal_inverse,
       (size.x * lower_y) * edges.horizontal_inverse},
      {edges.cross * edges.vertical_inverse,
       (negate(edges.offset_x) * size.y) * edges.vertical_inverse},
      {(edges.offset_y * edges.dx - right_x * edges.dy) *
           edges.vertical_inverse,
       (negate(size.y) * right_x) * edges.vertical_inverse},
  }};
  constexpr std::array<std::uint8_t, 4> sides{4, 8, 1, 2};
  std::uint8_t result = 0;
  for (unsigned i = 0; i < 4; ++i)
    if (unit_interval(parameters[i].rectangle_fraction) &&
        unit_interval(parameters[i].segment_fraction))
      result |= sides[i];
  return result;
}

std::uint8_t segment_rectangle_hit(SegmentPoint start, SegmentPoint end,
                                   SegmentPoint origin, SegmentPoint size,
                                   SegmentPoint *output) noexcept {
  const SegmentEdges edges(start, end, origin, size);
  const float lower_y = start.y - (origin.y + size.y);
  const float right_x = start.x - (size.x + origin.x);
  const std::array<EdgeParameters, 4> parameters{{
      {edges.cross * edges.horizontal_inverse,
       (edges.offset_y * size.x) * edges.horizontal_inverse},
      {(lower_y * edges.dx - edges.dy * edges.offset_x) *
           edges.horizontal_inverse,
       (lower_y * size.x) * edges.horizontal_inverse},
      {edges.cross * edges.vertical_inverse,
       (negate(edges.offset_x) * size.y) * edges.vertical_inverse},
      {(edges.offset_y * edges.dx - right_x * edges.dy) *
           edges.vertical_inverse,
       (right_x * negate(size.y)) * edges.vertical_inverse},
  }};
  constexpr std::array<std::uint8_t, 4> sides{4, 8, 1, 2};
  std::array<SegmentPoint, 4> points;
  std::array<std::uint8_t, 4> codes;
  unsigned count = 0;
  for (unsigned i = 0; i < 4; ++i) {
    const auto &edge = parameters[i];
    if (!unit_interval(edge.rectangle_fraction) ||
        !unit_interval(edge.segment_fraction))
      continue;
    points[count] = {edge.segment_fraction * edges.dx + start.x,
                     edge.segment_fraction * edges.dy + start.y};
    codes[count] = sides[i];
    if (count >= 2) {
      // Original side bytes at stack+0xe overlap point zero at stack+0x10.
      const unsigned shift = (count - 2) * 8;
      auto bits = std::bit_cast<std::uint32_t>(points[0].x);
      bits = (bits & ~(0xffu << shift)) | (std::uint32_t(sides[i]) << shift);
      points[0].x = std::bit_cast<float>(bits);
    }
    ++count;
  }
  if (!output || !count)
    return 0;
  unsigned selected = 0;
  if (count > 1 && !(distance_squared(start, points[1]) >=
                     distance_squared(start, points[0])))
    selected = 1;
  *output = points[selected];
  return codes[selected];
}
} // namespace animalwell
