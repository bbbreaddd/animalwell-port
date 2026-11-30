#include "animalwell/light_environment.hpp"
#include "handheld_profile.hpp"
#include "cpu.h"

#include <bit>
#include <cstddef>
#include <cstdint>

extern "C" void __real_F_140065780(CPU*);

// This bridge preserves the original RET convention used by generated callers.
// Only EAX is a return value; Win64 volatile argument registers are not outputs.
extern "C" void __wrap_F_140065780(CPU* cpu) {
    if (!aw::readable_profile_active()) {
        __real_F_140065780(cpu);
        return;
    }

    const auto* geometry = reinterpret_cast<const AwGeometryState*>(
        rd64(0x142be1e20ull));
    if (!geometry) {
        __real_F_140065780(cpu);
        return;
    }

    const auto x = std::bit_cast<std::int32_t>(std::uint32_t(cpu->rdx));
    const auto y = std::bit_cast<std::int32_t>(std::uint32_t(cpu->r8));
    const auto layer = std::bit_cast<std::int32_t>(std::uint32_t(cpu->r9));
    // The original overlay helper changes AX while retaining the upper half of
    // EAX from tile X. Keep those unusual full-width results on the original
    // path; the recovered API intentionally exposes only sixteen flag bits.
    if (x < 0 || x > 0xffff || (layer != 0 && layer != 1) || !cpu->rcx) {
        __real_F_140065780(cpu);
        return;
    }
    const auto* scene = reinterpret_cast<const std::byte*>(
        rd64(0x142d285f8ull));
    if (!scene) {
        __real_F_140065780(cpu);
        return;
    }

    const auto room = std::bit_cast<animalwell::RoomCoordinate>(
        std::uint16_t(rd16(cpu->rcx)));
    cpu->rax = animalwell::light_tile_flags({geometry, scene}, room, x, y, layer);
    cpu->rsp += 8;
}
