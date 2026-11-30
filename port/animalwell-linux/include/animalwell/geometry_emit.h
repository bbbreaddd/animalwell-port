#ifndef ANIMALWELL_GEOMETRY_EMIT_H
#define ANIMALWELL_GEOMETRY_EMIT_H
#include "animalwell/geometry_alloc.h"
#ifdef __cplusplus
extern "C" {
#endif

/* Runtime-initialized scratch directions used by F140002060.
   The original computes them in F1400026b0 and stores them at 0x1420db660 and
   0x1420db670. They are mutable globals there, so they are globals here too. */
extern float aw_geometry_step_a[4]; /* {0, 1, 0, 1} */
extern float aw_geometry_step_b[4]; /* {1, 0, 1, 0} */

/* Three eight-entry tables and their current indices, read by F140002210 from
   the containing context at +0x89dc48. The original does not bounds-check the
   indices; valid values are 0..7. */
typedef struct AwGeometryQuadTables {
    int32_t bins[8];                   /* +0x89dc48 packed-bin indices */
    int32_t bin_index;                 /* +0x89dc68 */
    int32_t attributes[8];             /* +0x89dc6c vertex attributes */
    int32_t attribute_index;           /* +0x89dc8c */
    struct { float x, y; } offsets[8]; /* +0x89dc90 whole-pixel offsets */
    int32_t offset_index;              /* +0x89dcd0 */
} AwGeometryQuadTables;

#define AW_GEOMETRY_QUAD_TABLES_OFFSET 0x89dc48u
AwGeometryQuadTables *aw_geometry_quad_tables(AwGeometryState *state);

/* F140002210: emit an offset quad whose starting corner is rotated.
   `selector` rotates which corner becomes vertex 0 and therefore which diagonal
   splits the quad. Valid selectors are 0..3; larger non-negative values are
   reduced modulo four (negative selectors index negatively in the original and
   are outside the domain). The selected offset pair is rounded to whole pixels
   before it is added to both positions. A full arena would make the original
   write through a null pointer; this reconstruction returns the reserved
   storage, or NULL without writing when the arena is full. The original's own
   return register is unused leftover data. Finite arguments and offset values
   whose rounding fits in int32 are required. */
void *aw_geometry_emit_rotated(AwGeometryState *state, float x, float y,
                               float width, float height, float u, float v,
                               float du, float dv, int32_t selector);

/* F140002060: emit one textured quad as six 0x20-byte vertices into a bin.
   Each vertex holds float4 (x, y, u, v) at +0x00 and a 32-bit attribute at
   +0x10; the remaining 12 bytes are left as they were. Vertices 4 and 5 are
   full 0x20-byte copies of vertices 0 and 2. The reserve is 0xc0 bytes and the
   bin's vertex counter grows by six.

   Returns the reserved vertex storage. The original has no failure branch: if
   the arena is full it would write through a null pointer. This reconstruction
   returns NULL and writes nothing in that out-of-domain case. A valid bin is in
   [0, 53); all other pointers must reference a live 300-block arena. */
void *aw_geometry_emit(AwGeometryState *state, int32_t attribute, int32_t bin,
                       float x, float y, float width, float height,
                       float u, float v, float du, float dv);

#ifdef __cplusplus
}
#endif
#endif
