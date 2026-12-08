#ifndef ANIMALWELL_GEOMETRY_QUERIES_H
#define ANIMALWELL_GEOMETRY_QUERIES_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct AwVertexBlock {
    uint8_t vertices[0x2000];
    struct AwVertexBlock *next;
    int32_t used_bytes;
} AwVertexBlock;

/* The untouched prefix remains opaque; this is not a complete game context.
   Its tail at +0x8a0080 is the 300-block vertex arena (0x2080 bytes per block). */
typedef struct AwGeometryState {
    uint8_t unknown[0xb01680];
    AwVertexBlock *heads[53];
    AwVertexBlock *tails[53];
    uint32_t allocated_blocks;
    uint32_t counts[53];
    uint32_t starts[53];
    uint32_t peak_blocks;  /* +0xb01b7c high-water mark maintained by the allocator */
    uint32_t saved_blocks; /* +0xb01b80 previous-frame count stored by the reset */
} AwGeometryState;

extern AwGeometryState *aw_geometry_state;
/* Original routines require a live context and bin in [0, 53). */
uint32_t aw_geometry_bin_count(int32_t bin);
uint32_t aw_geometry_bin_start(int32_t bin);
/* F1400019a0, with its subcontext pointer expressed as the containing context.
   A non-null output must hold every used byte. Blocks require 0..8192 used bytes;
   stride must be positive. Null output returns zero without changing starts. */
uint32_t aw_pack_geometry(AwGeometryState *state, void *output, int32_t stride);
/* Select bins for upload without changing their CPU geometry or counts.
   All53 starts are updated; mask bits above52 are ignored. */
uint32_t aw_pack_geometry_selected(AwGeometryState*,void* output,int32_t stride,uint64_t bins);

#ifdef __cplusplus
}
#endif
#endif
