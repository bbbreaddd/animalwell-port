#ifndef ANIMALWELL_GEOMETRY_PRIMITIVES_H
#define ANIMALWELL_GEOMETRY_PRIMITIVES_H
#include "animalwell/geometry_emit.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 0x140001cb0. Return the selected translation as (rounded x, rounded y,0,0).
 * The active floating-point rounding mode is used. Selected offsets must be
 * finite and round into int32_t; table indices must be in [0,8). */
void aw_geometry_rounded_offset(AwGeometryState *state, float result[4]);

/* 0x140001e70. Write three 0x20-byte vertices into caller-owned storage.
 * Each position is (float(x),float(y),0,0) + offset. The attribute occupies
 * +0x10; the twelve trailing bytes of each vertex are preserved. Offset and
 * output storage must not overlap. Original storage is 16-byte aligned.
 * The original's unused ninth argument is omitted. */
void aw_geometry_write_triangle(const float offset[4], void *output,
    int32_t x0, int32_t y0, int32_t x1, int32_t y1,
    int32_t x2, int32_t y2, int32_t attribute);


/* Position-writing part of 0x140001ef0. The two vertices add 0.5 to each
 * converted coordinate before the rounded translation. Attribute/tail layout
 * matches write_triangle; output holds 64 bytes and cannot overlap offset. */
void aw_geometry_write_line(const float offset[4], void *output,
    int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t attribute);


/* Reserve and write one primitive, retaining vertex tails. */
void *aw_geometry_emit_line(AwGeometryState*,int32_t x0,int32_t y0,
    int32_t x1,int32_t y1,int32_t bin,int32_t attribute);

#ifdef __cplusplus
}
#endif
#endif
