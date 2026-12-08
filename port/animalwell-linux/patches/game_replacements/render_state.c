#include "animalwell/render_state.h"
#include <string.h>

_Static_assert(sizeof(AwRenderOffset) == 8, "packed float2 value");

static const AwGeometryQuadTables *read_tables(const AwGeometryState *state) {
    return (const AwGeometryQuadTables *)(const void *)(state->unknown + AW_GEOMETRY_QUAD_TABLES_OFFSET);
}

void aw_render_attribute_set(AwGeometryState *state, int32_t value) {
    AwGeometryQuadTables *tables = aw_geometry_quad_tables(state);
    tables->attributes[tables->attribute_index] = value;
}

void aw_render_attribute_push(AwGeometryState *state, int32_t value) {
    AwGeometryQuadTables *tables = aw_geometry_quad_tables(state);
    int32_t index = tables->attribute_index;
    tables->attribute_index = index + 1;
    tables->attributes[index + 1] = value;
}

void aw_render_attribute_pop(AwGeometryState *state) {
    --aw_geometry_quad_tables(state)->attribute_index;
}

void aw_render_bin_set(AwGeometryState *state, int32_t bin) {
    AwGeometryQuadTables *tables = aw_geometry_quad_tables(state);
    tables->bins[tables->bin_index] = bin;
}

void aw_render_bin_push(AwGeometryState *state, int32_t bin) {
    AwGeometryQuadTables *tables = aw_geometry_quad_tables(state);
    int32_t index = tables->bin_index;
    tables->bin_index = index + 1;
    tables->bins[index + 1] = bin;
}

void aw_render_bin_pop(AwGeometryState *state) {
    --aw_geometry_quad_tables(state)->bin_index;
}

AwRenderOffset aw_render_offset_get(const AwGeometryState *state) {
    const AwGeometryQuadTables *tables = read_tables(state);
    AwRenderOffset result;
    memcpy(&result,&tables->offsets[tables->offset_index],sizeof(result));
    return result;
}


void aw_render_attribute_push_copy(AwGeometryState *state) {
    AwGeometryQuadTables *tables = aw_geometry_quad_tables(state);
    int32_t index = tables->attribute_index;
    tables->attributes[index + 1] = tables->attributes[index];
    ++tables->attribute_index;
}

void aw_render_bin_push_copy(AwGeometryState *state) {
    AwGeometryQuadTables *tables = aw_geometry_quad_tables(state);
    int32_t index = tables->bin_index;
    tables->bins[index + 1] = tables->bins[index];
    ++tables->bin_index;
}
