#include "animalwell/geometry_emit.h"
#include <string.h>

#define AW_QUAD_VERTICES 6
#define AW_QUAD_BYTES 0xc0
#define AW_VERTEX_STRIDE 0x20

_Static_assert(offsetof(AwGeometryQuadTables, bin_index) == 0x20, "quad tables");
_Static_assert(offsetof(AwGeometryQuadTables, attributes) == 0x24, "quad tables");
_Static_assert(offsetof(AwGeometryQuadTables, attribute_index) == 0x44,
               "quad tables");
_Static_assert(offsetof(AwGeometryQuadTables, offsets) == 0x48, "quad tables");
_Static_assert(offsetof(AwGeometryQuadTables, offset_index) == 0x88, "quad tables");

float aw_geometry_step_a[4] = {0.0f, 1.0f, 0.0f, 1.0f};
float aw_geometry_step_b[4] = {1.0f, 0.0f, 1.0f, 0.0f};

AwGeometryQuadTables *aw_geometry_quad_tables(AwGeometryState *state) {
    return (AwGeometryQuadTables *)(void *)(state->unknown + AW_GEOMETRY_QUAD_TABLES_OFFSET);
}

/* The original converts both offset lanes with cvtps2dq (not cvttps2dq), so it
   rounds according to the current mode and maps invalid values to INT_MIN. The
   default nearest-even mode is assumed. */
static float round_offset(float value) {
    float rounded = __builtin_nearbyintf(value);
    if (rounded != rounded || rounded < -2147483648.0f || rounded >= 2147483648.0f)
        return -2147483648.0f;
    return (float)(int32_t)rounded;
}

static void store_vertex(uint8_t *at, const float position[4], int32_t attribute) {
    /* The original writes a 16-byte position vector and a 32-bit attribute,
       leaving bytes +0x14..+0x1f untouched. */
    memcpy(at, position, 16);
    memcpy(at + 0x10, &attribute, sizeof attribute);
}

void *aw_geometry_emit(AwGeometryState *state, int32_t attribute, int32_t bin,
                       float x, float y, float width, float height,
                       float u, float v, float du, float dv) {
    uint8_t *base = aw_geometry_alloc(state, bin, AW_QUAD_BYTES, AW_QUAD_VERTICES);
    if (!base) return NULL;

    const float origin[4] = {x, y, u, v};
    const float delta[4] = {width, height, du, dv};
    float first[4];
    float opposite[4];
    float last[4];
    for (unsigned lane = 0; lane < 4; ++lane) {
        first[lane] = origin[lane] + aw_geometry_step_a[lane] * delta[lane];
        opposite[lane] = origin[lane] + delta[lane];
        last[lane] = origin[lane] + aw_geometry_step_b[lane] * delta[lane];
    }

    store_vertex(base + 0 * AW_VERTEX_STRIDE, origin, attribute);
    store_vertex(base + 1 * AW_VERTEX_STRIDE, first, attribute);
    store_vertex(base + 2 * AW_VERTEX_STRIDE, opposite, attribute);
    store_vertex(base + 3 * AW_VERTEX_STRIDE, last, attribute);
    /* The original copies whole 0x20-byte vertices, including the untouched tail. */
    memcpy(base + 4 * AW_VERTEX_STRIDE, base + 0 * AW_VERTEX_STRIDE, AW_VERTEX_STRIDE);
    memcpy(base + 5 * AW_VERTEX_STRIDE, base + 2 * AW_VERTEX_STRIDE, AW_VERTEX_STRIDE);
    return base;
}

void *aw_geometry_emit_rotated(AwGeometryState *state, float x, float y,
                               float width, float height, float u, float v,
                               float du, float dv, int32_t selector) {
    AwGeometryQuadTables *tables = aw_geometry_quad_tables(state);
    const int32_t bin = tables->bins[tables->bin_index];
    const int32_t attribute = tables->attributes[tables->attribute_index];
    const float offset_x = round_offset(tables->offsets[tables->offset_index].x);
    const float offset_y = round_offset(tables->offsets[tables->offset_index].y);

    uint8_t *base = aw_geometry_alloc(state, bin, AW_QUAD_BYTES, AW_QUAD_VERTICES);
    if (!base) return NULL;

    /* The original writes the four corners into a four-slot stack array starting
       at (signed byte)selector modulo four, then reads the slots in order. */
    int32_t corner = (int32_t)(int8_t)(selector & 0xff) % 4;
    if (corner < 0) corner += 4;

    const float px[4] = {x, x, x + width, x + width};
    const float py[4] = {y, y + height, y + height, y};
    const float pu[4] = {u, u, u + du, u + du};
    const float pv[4] = {v, v + dv, v + dv, v};

    for (int32_t index = 0; index < 4; ++index) {
        int32_t slot = index - corner;
        if (slot < 0) slot += 4;
        const float position[4] = {px[slot] + offset_x, py[slot] + offset_y,
                                   pu[index], pv[index]};
        store_vertex(base + index * AW_VERTEX_STRIDE, position, attribute);
    }
    memcpy(base + 4 * AW_VERTEX_STRIDE, base + 0 * AW_VERTEX_STRIDE, AW_VERTEX_STRIDE);
    memcpy(base + 5 * AW_VERTEX_STRIDE, base + 2 * AW_VERTEX_STRIDE, AW_VERTEX_STRIDE);
    return base;
}
