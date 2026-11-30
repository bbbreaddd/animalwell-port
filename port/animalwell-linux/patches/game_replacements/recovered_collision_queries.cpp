#include "animalwell/collision_displacement.hpp"
#include "animalwell/light_environment.hpp"
#include "animalwell/segment_rectangle.hpp"
#include "animalwell/tile_sweep.hpp"
#include "handheld_profile.hpp"
#include "cpu.h"
#include <bit>
#include <cstdint>
#include <cstring>

extern "C" void __real_F_1400ff700(CPU*);
extern "C" void __real_F_1400ffa30(CPU*);
extern "C" void __real_F_14006fb80(CPU*);
extern "C" void __real_F_1401000c0(CPU*);

namespace {
using animalwell::SegmentPoint;
SegmentPoint point(std::uint64_t packed) {
    return std::bit_cast<SegmentPoint>(packed);
}
bool enabled() {
    if (!aw::readable_profile_active()) return false;
    const auto* geometry = reinterpret_cast<const AwGeometryState*>(rd64(0x142be1e20ull));
    return geometry;
}
float negate(float value) {
    return std::bit_cast<float>(std::bit_cast<std::uint32_t>(value) ^ 0x80000000u);
}
// The original byte return retains point zero in RAX even when point one wins.
std::uint64_t hit_return(SegmentPoint start, SegmentPoint end, SegmentPoint origin,
                         SegmentPoint size, std::uint8_t code, std::uint8_t sides) {
    if (!code) return 0;
    const float dx = end.x - start.x, dy = end.y - start.y;
    const float ox = start.x - origin.x, oy = start.y - origin.y;
    float fraction;
    if (sides & 4) {
        const float inverse = 1.0f / (negate(dy) * size.x);
        fraction = (oy * size.x) * inverse;
    } else if (sides & 8) {
        const float inverse = 1.0f / (negate(dy) * size.x);
        fraction = ((start.y - (origin.y + size.y)) * size.x) * inverse;
    } else if (sides & 1) {
        const float inverse = 1.0f / (dx * size.y);
        fraction = (negate(ox) * size.y) * inverse;
    } else {
        const float inverse = 1.0f / (dx * size.y);
        fraction = ((start.x - (size.x + origin.x)) * negate(size.y)) * inverse;
    }
    SegmentPoint first{fraction * dx + start.x, fraction * dy + start.y};
    unsigned count = 0;
    for (const std::uint8_t side : {4, 8, 1, 2}) {
        if (!(sides & side)) continue;
        if (count >= 2) {
            const unsigned shift = (count - 2) * 8;
            auto bits = std::bit_cast<std::uint32_t>(first.x);
            first.x = std::bit_cast<float>((bits & ~(0xffu << shift)) |
                                           (std::uint32_t(side) << shift));
        }
        ++count;
    }
    return (std::bit_cast<std::uint64_t>(first) & ~0xffull) | code;
}
struct Environment {
    animalwell::LightEnvironment light;
    std::uint16_t mask;
    animalwell::TileSweepCell cell{};
    animalwell::TileSweepRectangle endpoint{};
    bool collided = false, endpoint_used = false;
};
std::uint16_t flags(void* user, animalwell::RoomCoordinate room,
                    std::int32_t x, std::int32_t y, std::int32_t layer) {
    auto& environment = *static_cast<Environment*>(user);
    const auto value = animalwell::light_tile_flags(environment.light, room, x, y, layer);
    environment.cell = {x, y};
    environment.collided = (value & environment.mask) != 0;
    return value;
}
animalwell::TileSweepRectangle rectangle(void* user, std::int32_t x, std::int32_t y) {
    auto& environment = *static_cast<Environment*>(user);
    const auto address = reinterpret_cast<std::uint64_t>(environment.light.scene) +
                         0x7b5d8 + std::uint64_t(y * 40 + x) * 8;
    environment.endpoint = std::bit_cast<animalwell::TileSweepRectangle>(rd64(address));
    environment.endpoint_used = true;
    return environment.endpoint;
}
} // namespace

extern "C" void __wrap_F_1400ff700(CPU* cpu) {
    if (!enabled()) return __real_F_1400ff700(cpu);
    cpu->rax = animalwell::segment_rectangle_sides(point(cpu->rcx), point(cpu->rdx),
                                                  point(cpu->r8), point(cpu->r9));
    cpu->rsp += 8;
}

extern "C" void __wrap_F_1400ffa30(CPU* cpu) {
    if (!enabled()) return __real_F_1400ffa30(cpu);
    const auto start = point(cpu->rcx), end = point(cpu->rdx);
    const auto origin = point(cpu->r8), size = point(cpu->r9);
    const auto sides = animalwell::segment_rectangle_sides(start, end, origin, size);
    // Three/four accepted corners overwrite the original saved XMM6/7 slots.
    if (std::popcount(unsigned(sides)) > 2) return __real_F_1400ffa30(cpu);
    const auto output = rds64(cpu->rsp + 40);
    SegmentPoint hit{};
    const auto code = animalwell::segment_rectangle_hit(start, end, origin, size,
                                                       output ? &hit : nullptr);
    if (code) wr64(output, std::bit_cast<std::uint64_t>(hit));
    cpu->rax = hit_return(start, end, origin, size, code, sides);
    cpu->rsp += 8;
}

extern "C" void __wrap_F_14006fb80(CPU* cpu) {
    if (!enabled()) return __real_F_14006fb80(cpu);
    const auto* scene = reinterpret_cast<const std::byte*>(rd64(0x142d285f8ull));
    if (!scene) return __real_F_14006fb80(cpu);
    const auto* geometry = reinterpret_cast<const AwGeometryState*>(rd64(0x142be1e20ull));
    const SegmentPoint start{cpu->xmm[1].f[0], cpu->xmm[2].f[0]};
    const SegmentPoint end{cpu->xmm[3].f[0], rdsf(cpu->rsp + 40)};
    const auto output = rds64(cpu->rsp + 48), cell_output = rds64(cpu->rsp + 64);
    const auto mask = std::uint16_t(rds32(cpu->rsp + 56));
    Environment environment{{geometry, scene}, mask};
    const animalwell::TileSweepCallbacks callbacks{&environment, flags, rectangle};
    SegmentPoint hit{};
    animalwell::TileSweepCell cell{};
    const auto code = animalwell::sweep_tiles(callbacks,
        std::bit_cast<animalwell::RoomCoordinate>(std::uint16_t(cpu->rcx)), start, end,
        mask, output ? &hit : nullptr, cell_output ? &cell : nullptr);
    if (environment.collided && cell_output)
        wr64(cell_output, std::bit_cast<std::uint64_t>(cell));
    if (code) wr64(output, std::bit_cast<std::uint64_t>(hit));
    SegmentPoint origin{float(environment.cell.x * 8), float(environment.cell.y * 8)};
    SegmentPoint size{8.0f, 8.0f};
    if (environment.endpoint_used) {
        const auto rect = environment.endpoint;
        origin = {float(std::int32_t(rect.x) * 8), float(std::int32_t(rect.y) * 8)};
        size = {float(std::int32_t(rect.width) * 8), float(std::int32_t(rect.height) * 8)};
    }
    const auto sides = code ? animalwell::segment_rectangle_sides(start, end, origin, size) : 0;
    cpu->rax = std::uint32_t(hit_return(start, end, origin, size, code, sides));
    cpu->rsp += 8;
}

extern "C" void __wrap_F_1401000c0(CPU* cpu) {
    if (!enabled()) return __real_F_1401000c0(cpu);
    const auto output = cpu->rcx, center_address = cpu->r9;
    const float radius = rdsf(cpu->rsp + 40);
    // The output may alias the center; this clear precedes the original load.
    wr64(output, 0);
    auto center = std::bit_cast<animalwell::CollisionPoint>(rd64(center_address));
    const auto normal = animalwell::displace_circle_from_rectangle(
        std::bit_cast<animalwell::CollisionPoint>(cpu->rdx),
        std::bit_cast<animalwell::CollisionPoint>(cpu->r8), center, radius);
    wr64(output, std::bit_cast<std::uint64_t>(normal));
    wr64(center_address, std::bit_cast<std::uint64_t>(center));
    cpu->rax = output;
    cpu->rsp += 8;
}
