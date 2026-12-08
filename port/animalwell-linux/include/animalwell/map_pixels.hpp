#pragma once
#include "animalwell/geometry_queries.h"
#include <cstdint>

namespace animalwell {
// Original 0x14006b820: update the 40x22 pixels for one room in the 800x528
// map texture at scene+0x2490b8, and set dirty bit0 at scene+0x3e5af4.
// Scene and geometry are independent original roots. They may alias when all
// queried world/atlas/scene ranges remain live. Ordinary rooms address the
// 20x24 output grid; off-grid inputs retain signed addressing and require valid
// backing for every computed read/write. Scene covers palette +0x46b2a4, save
// bitmaps and the complete texture. Geometry/world/atlas lookup preconditions
// follow light_environment. World slots provide at least 0x54 readable tail
// bytes; directory entries are -1 or valid room indices.
void update_room_map_pixels(void *scene, const AwGeometryState &geometry,
                            std::uint16_t packed_room);
} // namespace animalwell
