#include "animalwell/light_environment.hpp"
#include "animalwell/room_tiles.hpp"
#include "handheld_profile.hpp"
#include "cpu.h"
#include <bit>

extern "C" void __real_F_1400029e0(CPU*);

extern "C" void __wrap_F_1400029e0(CPU* cpu) {
    if (!aw::readable_profile_active()) {
        __real_F_1400029e0(cpu);
        return;
    }
    const auto* geometry = reinterpret_cast<const AwGeometryState*>(rd64(0x142be1e20ull));
    if (!geometry ||
        !cpu->rcx || !cpu->rdx) {
        __real_F_1400029e0(cpu);
        return;
    }
    const auto layer = std::bit_cast<std::int32_t>(rd32(cpu->rsp + 0x28));
    if (layer != 0 && layer != 1) {
        __real_F_1400029e0(cpu);
        return;
    }
    const auto room = std::bit_cast<animalwell::RoomCoordinate>(rd16(cpu->rdx));
    // Preserve the guest fallback's storage identity and any mutable contents.
    const auto& missing = *reinterpret_cast<const animalwell::Room*>(0x142098fb4ull);
    const auto& map = *reinterpret_cast<const animalwell::RoomMap*>(cpu->rcx);
    cpu->rax = reinterpret_cast<std::uintptr_t>(&animalwell::room_tile(map, missing, room,
        std::bit_cast<std::int32_t>(std::uint32_t(cpu->r8)),
        std::bit_cast<std::int32_t>(std::uint32_t(cpu->r9)), layer));
    cpu->rsp += 8;
}
