#include "animalwell/atlas.h"

_Static_assert(sizeof(AwAtlasRect) == 8, "atlas rectangle size");
_Static_assert(sizeof(AwSpriteAtlasEntry) == 10, "atlas entry stride");

const AwSpriteAtlasEntry *aw_atlas_entry(const AwSpriteAtlasEntry *atlas, uint16_t id) {
    return &atlas[id];
}

void aw_atlas_draw_tile(AwGeometryState *state, const AwSpriteAtlasEntry *atlas,
                        uint16_t id, int32_t x, int32_t y, int32_t frame,
                        uint8_t flip_x, uint8_t flip_y, uint8_t rotation) {
    const AwSpriteAtlasEntry *entry = &atlas[id];
    int32_t u = entry->width * frame + (flip_x ? entry->width : 0) + entry->x;
    int32_t v = (flip_y ? entry->height : 0) + entry->y;
    int32_t du = flip_x ? -(int32_t)entry->width : entry->width;
    int32_t dv = flip_y ? -(int32_t)entry->height : entry->height;
    aw_geometry_emit_rotated(state,(float)x,(float)y,(float)entry->width,(float)entry->height,
                             (float)u,(float)v,(float)du,(float)dv,rotation);
}

static int32_t mask_offset(uint8_t pair) {
    switch (pair & 3) {
    case 0: return 24;
    case 1: return 16;
    case 2: return 0;
    default: return 8;
    }
}

void aw_atlas_draw_masked_tile(AwGeometryState *state, int32_t x, int32_t y,
                               const AwAtlasRect *rect, uint8_t edges) {
    AwGeometryQuadTables *tables = aw_geometry_quad_tables(state);
    int32_t u = edges > 0 && edges < 16 ? mask_offset(edges) : 24;
    int32_t v = edges > 0 && edges < 16 ? mask_offset(edges >> 2) : 24;
    float px = (float)(int32_t)((float)x + tables->offsets[tables->offset_index].x);
    float py = (float)(int32_t)((float)y + tables->offsets[tables->offset_index].y);
    aw_geometry_emit(state,tables->attributes[tables->attribute_index],tables->bins[tables->bin_index],
                     px,py,8.0f,8.0f,(float)((int32_t)rect->x+u),(float)((int32_t)rect->y+v),8.0f,8.0f);
}

void aw_atlas_draw_rect(AwGeometryState *state, int32_t x, int32_t y, const AwAtlasRect *rect) {
    aw_geometry_emit_rotated(state,(float)x,(float)y,(float)rect->width,(float)rect->height,
                             (float)rect->x,(float)rect->y,(float)rect->width,(float)rect->height,0);
}

void aw_atlas_draw_scaled(AwGeometryState *state, const AwSpriteAtlasEntry *atlas,
                          uint16_t id, int32_t x, int32_t y, int32_t width, int32_t height,
                          int32_t frame, uint8_t flip_x, uint8_t flip_y, uint8_t rotation) {
    const AwSpriteAtlasEntry *entry = &atlas[id];
    int32_t u = entry->width * frame + (flip_x ? entry->width : 0) + entry->x;
    int32_t v = (flip_y ? entry->height : 0) + entry->y;
    int32_t du = flip_x ? -(int32_t)entry->width : entry->width;
    int32_t dv = flip_y ? -(int32_t)entry->height : entry->height;
    aw_geometry_emit_rotated(state,(float)x,(float)y,(float)width,(float)height,
                             (float)u,(float)v,(float)du,(float)dv,rotation);
}
