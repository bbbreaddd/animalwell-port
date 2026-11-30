#include "animalwell/light_environment.hpp"
#include "animalwell/particle_contact_idle.hpp"
#include "animalwell/tile_sweep.hpp"
#include "handheld_profile.hpp"
#include "cpu.h"
#include <bit>
#include <cstdlib>
#include <cstring>

extern "C" void __real_F_14003b590(CPU*);

namespace {
struct Environment {
    animalwell::LightEnvironment light;
};
std::uint32_t room(void* user) {
    const auto& environment = *static_cast<Environment*>(user);
    return animalwell::light_current_room(*environment.light.geometry);
}
std::uint16_t flags(void* user, animalwell::RoomCoordinate coordinate,
                    std::int32_t x, std::int32_t y, std::int32_t layer) {
    const auto& environment = *static_cast<Environment*>(user);
    return animalwell::light_tile_flags(environment.light, coordinate, x, y, layer);
}
animalwell::TileSweepRectangle rectangle(void* user, std::int32_t x,
                                         std::int32_t y) {
    const auto& environment = *static_cast<Environment*>(user);
    animalwell::TileSweepRectangle result;
    std::memcpy(&result, environment.light.scene + 0x7b5d8 +
                            std::size_t(y * 40 + x) * sizeof(result), sizeof(result));
    return result;
}
std::uint8_t trace(void* user, std::uint32_t packed,
                    animalwell::ParticleContactPoint from,
                    animalwell::ParticleContactPoint to,
                    animalwell::ParticleContactPoint& hit, std::uint32_t mask,
                    std::uint64_t extra) {
    if (extra != 0) std::abort();
    const animalwell::TileSweepCallbacks callbacks{user, flags, rectangle};
    animalwell::SegmentPoint point{hit.x, hit.y};
    const auto side = animalwell::sweep_tiles(
        callbacks, std::bit_cast<animalwell::RoomCoordinate>(std::uint16_t(packed)),
        {from.x, from.y}, {to.x, to.y}, std::uint16_t(mask), &point, nullptr);
    hit = {point.x, point.y};
    return side;
}
}

extern "C" void __wrap_F_14003b590(CPU* cpu) {
    if (!aw::readable_profile_active()) {
        __real_F_14003b590(cpu);
        return;
    }
    const auto* geometry = reinterpret_cast<const AwGeometryState*>(rd64(0x142be1e20ull));
    if (!geometry) {
        __real_F_14003b590(cpu);
        return;
    }
    const auto* scene = reinterpret_cast<const std::byte*>(rd64(0x142d285f8ull));
    if (!scene) {
        __real_F_14003b590(cpu);
        return;
    }
    Environment environment{{geometry, scene}};
    const animalwell::ParticleContactCallbacks callbacks{&environment, room, trace};
    auto& state = *reinterpret_cast<animalwell::ParticleContactState*>(cpu->rcx);
    animalwell::update_particle_contacts_static(state, callbacks);
    cpu->rsp += 8;
}
