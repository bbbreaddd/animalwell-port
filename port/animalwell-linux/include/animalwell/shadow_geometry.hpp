#pragma once
#include "animalwell/light_geometry.hpp"
#include "animalwell/geometry_primitives.h"

namespace animalwell {
struct ShadowGeometryCallbacks {
    void* user;
    void (*quad)(void*,LightInt2,LightInt2,LightInt2,LightInt2);
};

// 0x140052410–0x140052841. Emit the nearest horizontal and vertical rectangle
// edges as extruded quads. Inputs use signed 32-bit wrapping arithmetic.
// x86 preserves the original reciprocal-square-root estimate/refinement.
// Other architectures reproduce the documented Intel reference estimate.
void build_shadow_geometry(const ShadowGeometryCallbacks&,LightInt2 light,
    LightInt2 origin,LightInt2 size,std::int32_t distance);
// 0x1400ff5a0. Ordered inclusive bounds; NaNs reject containment.
bool light_point_in_rectangle(LightFloat2 point,LightFloat2 origin,LightFloat2 size) noexcept;
// 0x140018050. Reserve six vertices in the selected bin and write triangles
// (a,b,c)/(c,d,a), preserving per-vertex padding. Indices/offsets must satisfy
// the geometry APIs. Returns storage; an exhausted arena returns null rather
// than following the original null write outside its valid domain.
void* emit_geometry_quad(AwGeometryState&,LightInt2 a,LightInt2 b,LightInt2 c,LightInt2 d);
// Direct arena path for light geometry. Requires capacity for both quads.
void build_shadow_geometry(AwGeometryState&,LightInt2 light,LightInt2 origin,
    LightInt2 size,std::int32_t distance);
// Selected tables and arena obey the geometry APIs.
void emit_rectangle(AwGeometryState&, LightInt2 origin, LightInt2 size);
void emit_selected_line(AwGeometryState&, LightInt2, LightInt2);
void emit_selected_line(AwGeometryState&, LightInt2, LightInt2, std::int32_t attribute);
}
