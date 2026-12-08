#ifndef ANIMALWELL_RENDER_STATE_H
#define ANIMALWELL_RENDER_STATE_H
#include "animalwell/geometry_emit.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AwRenderOffset { float x, y; } AwRenderOffset;

/* Stack indices are 0..7. Push requires room and pop requires a prior push.
 * Attribute values are opaque. Popped slots retain their data. */
void aw_render_attribute_set(AwGeometryState *state, int32_t value);
void aw_render_attribute_push(AwGeometryState *state, int32_t value);
void aw_render_attribute_pop(AwGeometryState *state);

/* Original 0x14001a890/17e50/17eb0. Bin values are stored unchanged;
 * a subsequent draw requires a valid bin. Popped slots are retained. */
void aw_render_bin_set(AwGeometryState *state, int32_t bin);
void aw_render_bin_push(AwGeometryState *state, int32_t bin);
void aw_render_bin_pop(AwGeometryState *state);

/* The getter preserves signed zeros and NaN payloads. */
AwRenderOffset aw_render_offset_get(const AwGeometryState *state);

void aw_render_attribute_push_copy(AwGeometryState*);
void aw_render_bin_push_copy(AwGeometryState*);

#ifdef __cplusplus
}
#endif
#endif
