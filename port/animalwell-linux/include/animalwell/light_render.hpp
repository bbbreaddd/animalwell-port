#pragma once
#include "animalwell/light_environment.hpp"

namespace animalwell {
// Direct recovered path for original 0x140052100: tile/object queries and all
// radial/shadow primitives execute recovered code. Scene storage is independent
// from the writable geometry root. All environment, stack and arena domains
// apply; capacity must cover the complete light's output. Leaves black as the
// selected attribute. Exact shadow endpoints are verified on x86 SSE hosts.
void render_light_geometry(AwGeometryState&,const void* scene,const QueuedLight&);
}
