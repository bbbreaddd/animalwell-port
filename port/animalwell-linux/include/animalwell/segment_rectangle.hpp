#pragma once
#include <cstdint>

namespace animalwell {
struct SegmentPoint {
  float x, y;
};
// Sides are left=1, right=2, top=4, bottom=8. A segment wholly inside the
// rectangle crosses no edge and returns zero. Parallel/collinear edges are
// tested using the original divisions, without a separate epsilon rule.
std::uint8_t segment_rectangle_sides(SegmentPoint start, SegmentPoint end,
                                     SegmentPoint origin,
                                     SegmentPoint size) noexcept;
inline bool segment_rectangle_intersects(SegmentPoint start, SegmentPoint end,
                                         SegmentPoint origin,
                                         SegmentPoint size) noexcept {
  return segment_rectangle_sides(start, end, origin, size) != 0;
}
// Select the nearest of the first two accepted edge hits, in top/bottom/left/
// right order. A null output returns zero even when the segment crosses edges.
// Exact corner duplicates retain the original output-point byte aliasing.
std::uint8_t segment_rectangle_hit(SegmentPoint start, SegmentPoint end,
                                   SegmentPoint origin, SegmentPoint size,
                                   SegmentPoint *output) noexcept;
} // namespace animalwell
