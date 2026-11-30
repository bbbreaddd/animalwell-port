#ifndef ANIMALWELL_GEOMETRY_ALLOC_H
#define ANIMALWELL_GEOMETRY_ALLOC_H
#include "animalwell/geometry_queries.h"
#ifdef __cplusplus
extern "C" {
#endif

/* F1400018c0: reserve `bytes` of vertex storage in one bin.
   The original receives the geometry subcontext; this API takes the containing
   context whose arena starts at +0x8a0080. Returns the first writable byte of a
   block, or NULL without changing any state when `bytes` exceeds 8192 or all
   300 blocks are already allocated. On success `block->used_bytes` advances and
   `state->counts[bin]` grows by `count`. A valid bin is in [0, 53); the original
   does not bounds-check it. `bytes` must be non-negative for defined behavior. */
void *aw_geometry_alloc(AwGeometryState *state, int32_t bin, int32_t bytes,
                        int32_t count);

#ifdef __cplusplus
}
#endif
#endif
