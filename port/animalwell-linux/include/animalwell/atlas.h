#ifndef ANIMALWELL_ATLAS_H
#define ANIMALWELL_ATLAS_H
#include "animalwell/geometry_emit.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AwAtlasRect { int16_t x, y, width, height; } AwAtlasRect;

/* Ten-byte entries in asset 254, following its twelve-byte header. */
typedef struct AwSpriteAtlasEntry {
    int16_t x, y, width, height;
    uint16_t flags;
} AwSpriteAtlasEntry;

/* 0x14001a420 with an explicit atlas table. id must address a live entry. */
const AwSpriteAtlasEntry *aw_atlas_entry(const AwSpriteAtlasEntry *atlas, uint16_t id);

/* 0x14001a6a0. Use atlas dimensions and advance frames horizontally.
 * UV products and sums must fit int32_t. */
void aw_atlas_draw_tile(AwGeometryState *state, const AwSpriteAtlasEntry *atlas,
                        uint16_t id, int32_t x, int32_t y, int32_t frame,
                        uint8_t flip_x, uint8_t flip_y, uint8_t rotation);

/* 0x14001a4a0. Select an 8x8 subtile by a four-bit edge mask; other byte
 * values select the default subtile at +24/+24. Add the selected translation
 * before truncating positions toward zero, then use the plain quad emitter.
 * Translated positions must be finite and truncate into int32_t.
 *
 * All drawing APIs require valid table indices, a live arena with capacity,
 * disjoint inputs, and finite translations in the emitter's valid domain.
 * Rotations are 0..3. These routines do not validate untrusted input. */
void aw_atlas_draw_masked_tile(AwGeometryState *state, int32_t x, int32_t y,
                               const AwAtlasRect *rect, uint8_t edges);

void aw_atlas_draw_rect(AwGeometryState*,int32_t x,int32_t y,const AwAtlasRect*);
void aw_atlas_draw_scaled(AwGeometryState*,const AwSpriteAtlasEntry*,uint16_t id,
    int32_t x,int32_t y,int32_t width,int32_t height,int32_t frame,
    uint8_t flip_x,uint8_t flip_y,uint8_t rotation);

#ifdef __cplusplus
}
#endif
#endif
