#include "animalwell/sprite_render.h"
#include <stddef.h>

_Static_assert(sizeof(AwSpriteAnimation) == 6, "animation stride");
_Static_assert(sizeof(AwSpritePart) == 12, "part stride");
_Static_assert(_Alignof(AwSpritePart) == 1, "serialized parts can start at odd offsets");
_Static_assert(sizeof(AwSprite) == 0x30, "sprite size");
_Static_assert(offsetof(AwSprite, width) == 4, "canvas dimensions");
_Static_assert(offsetof(AwSprite, layer_count) == 8, "layer count");
_Static_assert(offsetof(AwSprite, animation_count) == 0xd, "animation count");
_Static_assert(offsetof(AwSprite, animations) == 0x10, "animation table");
_Static_assert(offsetof(AwSprite, part_indices) == 0x18, "frame table");
_Static_assert(offsetof(AwSprite, parts) == 0x20, "part table");

static int32_t aw_sprite_animation_frame(const AwSprite *sprite, int32_t animation, int32_t tick) {
    if (animation >= sprite->animation_count) animation = sprite->animation_count - 1;
    const AwSpriteAnimation *range = &sprite->animations[animation];
    int32_t distance = (int32_t)range->last_frame - range->first_frame;
    int32_t length = distance + 1;
    switch (range->mode) {
    case 0:
        tick %= length;
        break;
    case 1:
        tick = distance - (tick % length + (tick < 0 ? length : 0));
        break;
    case 2:
        if (distance > 0) {
            int32_t period = 2 * distance;
            tick %= period;
            if (tick > distance) tick = period - tick;
        } else {
            tick = 0;
        }
        break;
    }
    return tick + range->first_frame;
}

static AwSpritePart *aw_sprite_frame_part(AwSpritePart *out, const AwSprite *sprite,
                                 int32_t frame, int32_t layer) {
    int32_t index = (frame % sprite->frame_count) * sprite->layer_count + layer;
    uint8_t part = sprite->part_indices[index];
    if (part == 255) *out = (AwSpritePart){0};
    else *out = sprite->parts[part];
    return out;
}

static AwSpritePart *aw_sprite_animation_part(AwSpritePart *out, const AwSprite *sprite,
                                      int32_t tick, int32_t layer, int32_t animation) {
    if (layer >= sprite->layer_count) layer = sprite->layer_count - 1;
    int32_t frame = aw_sprite_animation_frame(sprite, animation, tick);
    uint8_t index = sprite->part_indices[frame * sprite->layer_count + layer];
    if (index == 255) *out = (AwSpritePart){0};
    else *out = sprite->parts[index];
    return out;
}

_Static_assert(sizeof(AwSpriteAtlasEntry) == 10, "atlas entry stride");
_Static_assert(sizeof(AwSpriteLayer) == 3, "layer metadata stride");
_Static_assert(offsetof(AwSprite, layers) == 0x28, "layer metadata pointer");

static int16_t signed_word(int32_t value) {
    uint32_t bits = (uint32_t)value;
    return (int16_t)((int32_t)(bits & 0x7fff) - (int32_t)(bits & 0x8000));
}

static void aw_sprite_draw_part(AwGeometryState *state, int32_t atlas_x, int32_t atlas_y,
                         int16_t canvas_width, int16_t canvas_height, AwSpritePart *part,
                         uint8_t flip_x, uint8_t flip_y, uint8_t rotation) {
    if (flip_x) part->offset_x = signed_word((int32_t)canvas_width - part->offset_x - part->width);
    if (flip_y) part->offset_y = signed_word((int32_t)canvas_height - part->offset_y - part->height);
    int16_t x = part->offset_x, y = part->offset_y;
    int16_t width = part->width, height = part->height;
    switch (rotation) {
    case 1:
        x = signed_word((int32_t)canvas_height - part->offset_y - part->height);
        y = part->offset_x;
        width = part->height; height = part->width;
        break;
    case 2:
        x = signed_word((int32_t)canvas_width - part->offset_x - part->width);
        y = signed_word((int32_t)canvas_height - part->offset_y - part->height);
        break;
    case 3:
        x = part->offset_y;
        y = signed_word((int32_t)canvas_width - part->offset_x - part->width);
        width = part->height; height = part->width;
        break;
    }
    int32_t u = atlas_x + part->atlas_x + (flip_x ? part->width : 0);
    int32_t v = atlas_y + part->atlas_y + (flip_y ? part->height : 0);
    int32_t du = flip_x ? -(int32_t)part->width : part->width;
    int32_t dv = flip_y ? -(int32_t)part->height : part->height;
    aw_geometry_emit_rotated(state, (float)x, (float)y, (float)width, (float)height,
                             (float)u, (float)v, (float)du, (float)dv, rotation);
}

static void aw_sprite_draw_layer(AwGeometryState *state, const AwSpriteAtlasEntry *atlas,
                          const AwSprite *sprite, int32_t tick, int32_t layer,
                          int32_t animation, uint8_t flip_x, uint8_t flip_y,
                          uint8_t rotation) {
    const AwSpriteLayer *metadata = &sprite->layers[layer];
    if (!metadata->enabled) return;
    AwSpritePart part;
    if (animation == -1) aw_sprite_frame_part(&part, sprite, tick, layer);
    else aw_sprite_animation_part(&part, sprite, tick, layer, animation);

    AwGeometryQuadTables *tables = aw_geometry_quad_tables(state);
    uint8_t *alpha = (uint8_t *)&tables->attributes[tables->attribute_index] + 3;
    *alpha = (uint8_t)(int32_t)((float)*alpha * 0x1.010102p-8f * (float)metadata->alpha);
    tables->bins[tables->bin_index + 1] = tables->bins[tables->bin_index];
    ++tables->bin_index;
    int32_t *bin = &tables->bins[tables->bin_index];
    /* Original snapshots these before any normal-map pass writes vertices. */
    const AwSpriteAtlasEntry *entry = &atlas[sprite->id];
    const int32_t atlas_x = entry->x, atlas_y = entry->y;
    switch (metadata->material) {
    case 8:
        tables->attributes[tables->attribute_index] = -1;
        *bin = 51;
        break;
    case 14:
        *bin = 4;
        break;
    case 16:
        switch (*bin) {
        case 2: *bin = 7; break;
        case 9: *bin = 10; break;
        case 14: *bin = 16; break;
        case 17: *bin = 18; break;
        case 23: *bin = 27; break;
        }
        break;
    }
    AwSpritePart draw = part;
    aw_sprite_draw_part(state, atlas_x, atlas_y, sprite->width, sprite->height,
                         &draw, flip_x, flip_y, rotation);
    if (*bin == 4) {
        tables->bins[tables->bin_index + 1] = 4;
        ++tables->bin_index;
        if (flip_x) {
            tables->bins[tables->bin_index] = 5;
            draw = part;
            aw_sprite_draw_part(state, atlas_x, atlas_y, sprite->width, sprite->height,
                                 &draw, flip_x, flip_y, rotation);
        }
        if (flip_y) {
            tables->bins[tables->bin_index] = 6;
            draw = part;
            aw_sprite_draw_part(state, atlas_x, atlas_y, sprite->width, sprite->height,
                                 &draw, flip_x, flip_y, rotation);
        }
        --tables->bin_index;
    }
    --tables->bin_index;
}

void aw_sprite_draw_all(AwGeometryState *state, const AwSpriteAtlasEntry *atlas,
                        const AwSprite *sprite, int32_t tick, int32_t animation,
                        float x, float y, int32_t attribute, uint8_t flip_x,
                        uint8_t flip_y, uint8_t rotation) {
    AwGeometryQuadTables *tables = aw_geometry_quad_tables(state);
    int32_t index = tables->offset_index;
    tables->offsets[index+1].x = x + tables->offsets[index].x;
    tables->offsets[index+1].y = y + tables->offsets[index].y;
    ++tables->offset_index;
    ++tables->attribute_index;
    tables->attributes[tables->attribute_index] = attribute;
    for (int32_t layer = 0; layer < sprite->layer_count; ++layer)
        aw_sprite_draw_layer(state,atlas,sprite,tick,layer,animation,flip_x,flip_y,rotation);
    --tables->attribute_index;
    --tables->offset_index;
}
