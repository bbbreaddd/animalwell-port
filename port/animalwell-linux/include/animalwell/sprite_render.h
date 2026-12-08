#ifndef ANIMALWELL_SPRITE_RENDER_H
#define ANIMALWELL_SPRITE_RENDER_H
#include "animalwell/atlas.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct __attribute__((packed)) AwSpriteAnimation {
    int16_t first_frame;
    int16_t last_frame;
    uint8_t mode;
    uint8_t reserved;
} AwSpriteAnimation;

typedef struct __attribute__((packed)) AwSpritePart {
    int16_t atlas_x, atlas_y;
    int16_t offset_x, offset_y;
    int16_t width, height;
} AwSpritePart;

typedef struct AwSpriteLayer {
    uint8_t material;
    uint8_t alpha;
    uint8_t enabled;
} AwSpriteLayer;

typedef struct AwSprite {
    uint16_t id;
    uint8_t reserved_02[2];
    int16_t width, height;
    int16_t layer_count, frame_count;
    uint8_t part_count, animation_count;
    uint8_t reserved_0e[2];
    const AwSpriteAnimation *animations;
    const uint8_t *part_indices;
    const AwSpritePart *parts;
    const AwSpriteLayer *layers;
} AwSprite;

/* Draw all layers, borrowing the sprite's live animation/frame/part tables.
 * animation == -1 uses tick as a raw frame; otherwise select its animation.
 * Indices and signed frame remainders must address readable table storage.
 * Geometry has room for all layer passes; rotation is 0..3. Sprite/atlas
 * storage must not alias render tables or arena writes. Offset and attribute
 * stack indices are at most 6; bin index is at most 5. Push translation and
 * attribute, draw layers in order, then pop; overwritten stack slots remain.
 * Layer alpha applies cumulatively to the pushed attribute. */
void aw_sprite_draw_all(AwGeometryState *state, const AwSpriteAtlasEntry *atlas,
                        const AwSprite *sprite, int32_t tick, int32_t animation,
                        float x, float y, int32_t attribute, uint8_t flip_x,
                        uint8_t flip_y, uint8_t rotation);

#ifdef __cplusplus
}
#endif
#endif
