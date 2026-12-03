#pragma once
#include "animalwell/geometry_primitives.h"
#include <cstdint>

namespace animalwell {
// 0x140018fa0. Emit a 24-triangle fan using the selected bin, attribute and
// rounded translation. Radii are signed pixel extents, not diameters. Vertex
// tails are retained. Arena/table preconditions match the primitive module.
// The default floating-point environment and scalar CRT sin/cos path are used.
// Full arenas return nullptr instead of the original's out-of-domain null write.
void* emit_radial_geometry(AwGeometryState*,std::int32_t x,std::int32_t y,
                          std::int32_t radius_x,std::int32_t radius_y);
// 0x1400191e0. Truncate each float coordinate separately, then emit the same
// fan with radius duplicated on both axes. Invalid x86 conversions use INT_MIN.
void* emit_radial_geometry(AwGeometryState*,float x,float y,std::int32_t radius);

// For the audited note renderer's all-zero RGBA fan in bin 34, retain at most
// one degenerate triangle so the logical nonempty condition stays true while
// avoiding invisible fan construction and upload. False means no mutation and
// the caller must use its existing path. Call-site/profile eligibility belongs
// to the wrapper, not this geometry helper; other radial producers must not use
// this shortcut merely because their attribute happens to be zero.
bool collapse_zero_radial_geometry(AwGeometryState*);
}
