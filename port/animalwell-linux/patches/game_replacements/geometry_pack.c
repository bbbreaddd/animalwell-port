#include "animalwell/geometry_queries.h"
#include <string.h>

uint32_t aw_pack_geometry_selected(AwGeometryState *state, void *output, int32_t stride, uint64_t bins) {
    if (!output) return 0;
    uint8_t *destination = output;
    uint32_t vertices = 0;
    for (unsigned bin = 0; bin < 53; ++bin) {
        state->starts[bin] = vertices;
        if (!(bins & (UINT64_C(1) << bin))) continue;
        for (const AwVertexBlock *block = state->heads[bin]; block; block = block->next) {
            memmove(destination, block->vertices, (size_t)block->used_bytes);
            destination += block->used_bytes;
            /* The original divides each block separately, not the total bytes. */
            vertices += (uint32_t)(block->used_bytes / stride);
        }
    }
    return vertices;
}

uint32_t aw_pack_geometry(AwGeometryState *state, void *output, int32_t stride) {
    return aw_pack_geometry_selected(state,output,stride,UINT64_MAX);
}
