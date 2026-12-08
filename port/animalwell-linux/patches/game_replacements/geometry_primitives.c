#include "animalwell/geometry_primitives.h"
#include <string.h>

void aw_geometry_rounded_offset(AwGeometryState *state, float result[4]) {
    const AwGeometryQuadTables *tables = aw_geometry_quad_tables(state);
    const int32_t index = tables->offset_index;
    result[0] = (float)(int32_t)__builtin_nearbyintf(tables->offsets[index].x);
    result[1] = (float)(int32_t)__builtin_nearbyintf(tables->offsets[index].y);
    result[2] = 0.0f;
    result[3] = 0.0f;
}

static void write_vertex(uint8_t *output, const float position[4], int32_t attribute) {
    memcpy(output, position, 16);
    memcpy(output + 0x10, &attribute, sizeof attribute);
}

void aw_geometry_write_triangle(const float offset[4], void *output,
    int32_t x0, int32_t y0, int32_t x1, int32_t y1,
    int32_t x2, int32_t y2, int32_t attribute) {
    const int32_t coordinates[3][2] = {{x0,y0},{x1,y1},{x2,y2}};
    uint8_t *bytes = output;
    for (unsigned i = 0; i < 3; ++i) {
        const float position[4] = {
            (float)coordinates[i][0] + offset[0],
            (float)coordinates[i][1] + offset[1],
            0.0f + offset[2], 0.0f + offset[3]
        };
        write_vertex(bytes + i * 0x20, position, attribute);
    }
}

void aw_geometry_write_line(const float offset[4], void *output,
    int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t attribute) {
    const int32_t coordinates[2][2] = {{x0,y0},{x1,y1}};
    uint8_t *bytes = output;
    for (unsigned i = 0; i < 2; ++i) {
        const float x = (float)coordinates[i][0] + 0.5f;
        const float y = (float)coordinates[i][1] + 0.5f;
        const float position[4] = {x + offset[0], y + offset[1], 0.0f, 0.0f};
        write_vertex(bytes + i * 0x20, position, attribute);
    }
}

void *aw_geometry_emit_line(AwGeometryState *state,
    int32_t x0, int32_t y0, int32_t x1, int32_t y1,
    int32_t bin, int32_t attribute) {
    float offset[4];
    aw_geometry_rounded_offset(state, offset);
    void *output = aw_geometry_alloc(state, bin, 0x40, 2);
    if (output) aw_geometry_write_line(offset, output, x0, y0, x1, y1, attribute);
    return output;
}
