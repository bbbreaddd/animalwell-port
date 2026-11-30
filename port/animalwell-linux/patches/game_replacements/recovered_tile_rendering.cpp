#include "animalwell/atlas.h"
#include "animalwell/light_environment.hpp"
#include "handheld_profile.hpp"
#include "cpu.h"
#include <bit>
#include <cstring>
#include <cmath>

extern "C" void __real_F_140048090(CPU*);
extern "C" void __real_F_14001a6a0(CPU*);
extern "C" void __real_F_14001a4a0(CPU*);

namespace {
AwGeometryState* geometry_for(CPU* cpu) {
    if (!aw::readable_profile_active()) return nullptr;
    auto* state = reinterpret_cast<AwGeometryState*>(rd64(0x142be1e20ull));
    if (!state ||
        (cpu->mxcsr & 0x6000u) != 0) return nullptr;
    return state;
}
const AwSpriteAtlasEntry* atlas_for(AwGeometryState* state) {
    const AwSpriteAtlasEntry* atlas;
    std::memcpy(&atlas, reinterpret_cast<const unsigned char*>(state) + 0x89d068, sizeof(atlas));
    return atlas;
}
std::int32_t integer(std::uint64_t value) {
    return std::bit_cast<std::int32_t>(std::uint32_t(value));
}
bool has_registered_sprite(const AwGeometryState& state, std::uint16_t id) {
    return state.unknown[0x89d070 + id] != 255;
}
bool plain_tile_id(std::uint16_t id) {
    // These IDs take content/progression/animation paths before the ordinary
    // atlas/sprite dispatch. Leave every such path on the original code.
    return !((id >= 6 && id <= 9) || (id >= 13 && id <= 30) ||
             (id >= 125 && id <= 175) || id == 0x59 || id == 0x115 ||
             id == 0x162 || id == 0x15a || id == 0x17f ||
             (id >= 0x18a && id <= 0x18c) || id == 0x1cf);
}
}

extern "C" void __wrap_F_140048090(CPU* cpu) {
    auto* state = geometry_for(cpu);
    if (!state) { __real_F_140048090(cpu); return; }
    const auto tile = rd32(cpu->rsp + 0x38);
    const auto id = std::uint16_t(tile);
    const auto* atlas = atlas_for(state);
    if (!atlas || !plain_tile_id(id) || (atlas[id].flags & 0x3680u) != 0 ||
        has_registered_sprite(*state, id)) {
        __real_F_140048090(cpu);
        return;
    }
    const auto* tables = aw_geometry_quad_tables(state);
    const auto bin = tables->bins[tables->bin_index];
    const auto offset = tables->offsets[tables->offset_index];
    // Empty triangles cover no samples in the background/foreground tile bins.
    if (id == 0 && atlas[id].width == 0 && atlas[id].height == 0 &&
        (bin == 2 || bin == 23) && std::isfinite(offset.x) && std::isfinite(offset.y)) {
        cpu->rsp += 8;
        return;
    }
    aw_atlas_draw_tile(state, atlas, id, integer(cpu->rcx), integer(cpu->rdx), 0,
                       std::uint8_t((tile >> 24) & 1), std::uint8_t((tile >> 25) & 1),
                       std::uint8_t((tile >> 26) & 3));
    cpu->rsp += 8;
}

extern "C" void __wrap_F_14001a6a0(CPU* cpu) {
    auto* state = geometry_for(cpu);
    const auto* atlas = state ? atlas_for(state) : nullptr;
    if (!atlas) { __real_F_14001a6a0(cpu); return; }
    const auto rotation = rd8(cpu->rsp + 0x38);
    if (rotation > 3) { __real_F_14001a6a0(cpu); return; }
    const auto id = std::uint16_t(cpu->r8);
    const auto frame = integer(cpu->r9);
    // Frame offsets must fit the recovered emitter's integer API. Keep the
    // original wrapping/out-of-domain cases on their existing path.
    const auto product = std::int64_t(atlas[id].width) * frame;
    const auto flipped = product + (rd8(cpu->rsp + 0x28) ? atlas[id].width : 0);
    const auto u = flipped + atlas[id].x;
    if (product < INT32_MIN || product > INT32_MAX || flipped < INT32_MIN ||
        flipped > INT32_MAX || u < INT32_MIN || u > INT32_MAX) {
        __real_F_14001a6a0(cpu); return;
    }
    aw_atlas_draw_tile(state, atlas, id, integer(cpu->rcx), integer(cpu->rdx), frame,
                       rd8(cpu->rsp + 0x28), rd8(cpu->rsp + 0x30), rotation);
    cpu->rsp += 8;
}

extern "C" void __wrap_F_14001a4a0(CPU* cpu) {
    auto* state = geometry_for(cpu);
    if (!state || !cpu->r8) { __real_F_14001a4a0(cpu); return; }
    const auto* tables = aw_geometry_quad_tables(state);
    const auto offset = tables->offsets[tables->offset_index];
    const float px = float(integer(cpu->rcx)) + offset.x;
    const float py = float(integer(cpu->rdx)) + offset.y;
    if (!(px >= -2147483648.0f && px < 2147483648.0f &&
          py >= -2147483648.0f && py < 2147483648.0f)) {
        __real_F_14001a4a0(cpu); return;
    }
    std::memcpy(aw_geometry_step_a, reinterpret_cast<const void*>(0x1420db660ull), 16);
    std::memcpy(aw_geometry_step_b, reinterpret_cast<const void*>(0x1420db670ull), 16);
    aw_atlas_draw_masked_tile(state, integer(cpu->rcx), integer(cpu->rdx),
        reinterpret_cast<const AwAtlasRect*>(cpu->r8), std::uint8_t(cpu->r9));
    cpu->rsp += 8;
}
