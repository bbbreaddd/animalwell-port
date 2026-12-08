#include "animalwell/light_environment.hpp"
#include "animalwell/vine_environment.hpp"
#include "animalwell/vine_simulation.hpp"
#include "handheld_profile.hpp"
#include "cpu.h"
#include <cstddef>
#include <cstring>

extern "C" void __real_F_1400cb970(CPU*);

namespace {
struct Environment {
    const std::byte* context;
};
template<class T> T read(const std::byte* base, std::size_t offset) {
    T value;
    std::memcpy(&value, base + offset, sizeof(value));
    return value;
}
const std::byte* geometry_root() {
    return reinterpret_cast<const std::byte*>(rd64(0x142be1e20ull));
}
const std::byte* scene_root() {
    return reinterpret_cast<const std::byte*>(rd64(0x142d285f8ull));
}
bool motion_disabled(void*) {
    return read<std::uint8_t>(geometry_root(), 0x89ff6a) != 0;
}
animalwell::VineContextPosition drawable(void*) {
    return read<animalwell::VineContextPosition>(geometry_root(), 0x89ffa8);
}
animalwell::VineContextPosition previous_position(void*) {
    return read<animalwell::VineContextPosition>(scene_root(), 0x466b78);
}
animalwell::VineContextPosition current_position(void*) {
    return read<animalwell::VineContextPosition>(geometry_root(), 0x89ffb0);
}
animalwell::VinePoint motion(void* user) {
    const animalwell::VineEnvironmentCallbacks callbacks{
        user, motion_disabled, drawable, previous_position, current_position};
    const auto result = animalwell::vine_context_motion(callbacks);
    return {result.x, result.y};
}
animalwell::VineCollisionView colliders(void*) {
    const auto* scene = scene_root();
    return {reinterpret_cast<const animalwell::VineCollisionEntry*>(scene + 0x7d968),
            read<std::int32_t>(scene, 0x7d960)};
}
animalwell::VineListView vines(void* user) {
    const auto& environment = *static_cast<Environment*>(user);
    const auto* room = read<const std::byte*>(environment.context, 0x7d08);
    return {read<animalwell::VineInstance*>(room, 0x458),
            read<std::int32_t>(room, 0x450)};
}
}

extern "C" void __wrap_F_1400cb970(CPU* cpu) {
    if (!aw::readable_profile_active()) {
        __real_F_1400cb970(cpu);
        return;
    }
    const auto* geometry = reinterpret_cast<const AwGeometryState*>(geometry_root());
    if (!geometry ||
        !scene_root()) {
        __real_F_1400cb970(cpu);
        return;
    }
    Environment environment{reinterpret_cast<const std::byte*>(cpu->rcx)};
    const animalwell::VineRoomCallbacks callbacks{{&environment, motion}, colliders, vines};
    // Fewer constraint passes reduce decorative foliage work at the same update rate.
    animalwell::update_room_vines(callbacks, 2);
    cpu->rsp += 8;
}
