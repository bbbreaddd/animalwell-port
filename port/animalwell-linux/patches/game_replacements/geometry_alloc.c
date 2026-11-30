#include "animalwell/geometry_alloc.h"

#define AW_ARENA_OFFSET 0x8a0080u
#define AW_BLOCK_STRIDE 0x2080u
#define AW_BLOCK_BYTES 0x2000
#define AW_BLOCK_LIMIT 0x12b

void *aw_geometry_alloc(AwGeometryState *state, int32_t bin, int32_t bytes,
                        int32_t count) {
    AwVertexBlock *block;
    int32_t used;

    if (bytes > AW_BLOCK_BYTES) return NULL;

    block = state->tails[bin];
    if (block) {
        used = block->used_bytes;
        if (used + bytes < AW_BLOCK_BYTES + 1) goto use_block;
    }

    {
        int32_t index = (int32_t)state->allocated_blocks;
        if (index > AW_BLOCK_LIMIT) return NULL;
        state->allocated_blocks = (uint32_t)(index + 1);
        block = (AwVertexBlock *)((uint8_t *)state + AW_ARENA_OFFSET +
                                  (ptrdiff_t)index * AW_BLOCK_STRIDE);
        if (!state->heads[bin]) state->heads[bin] = block;
        else state->tails[bin]->next = block;
        state->tails[bin] = block;
        if ((int32_t)state->peak_blocks < (int32_t)state->allocated_blocks)
            state->peak_blocks = state->allocated_blocks;
        block->used_bytes = 0;
        block->next = NULL;
        used = 0;
    }

use_block:
    block->used_bytes = used + bytes;
    state->counts[bin] += (uint32_t)count;
    return (uint8_t *)block + used;
}
