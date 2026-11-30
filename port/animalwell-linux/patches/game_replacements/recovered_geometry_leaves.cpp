#include "animalwell/geometry_emit.h"
#include "animalwell/geometry_primitives.h"
#include "animalwell/light_environment.hpp"
#include "animalwell/radial_geometry.hpp"
#include "handheld_profile.hpp"
#include "cpu.h"
#include <cstring>

extern "C" void __real_F_140001e70(CPU*);
extern "C" void __real_F_140002060(CPU*);
extern "C" void __real_F_140002210(CPU*);
extern "C" void __real_F_140018fa0(CPU*);

namespace {
AwGeometryState* eligible_geometry() {
    if (!aw::readable_profile_active()) return nullptr;
    auto* geometry = reinterpret_cast<AwGeometryState*>(rd64(0x142be1e20ull));
    return geometry;
}
std::int32_t integer(CPU* cpu, unsigned offset) {
    return static_cast<std::int32_t>(rd32(cpu->rsp + offset));
}
float scalar(CPU* cpu, unsigned offset) {
    return rdsf(cpu->rsp + offset);
}
}

extern "C" void __wrap_F_140001e70(CPU* cpu) {
    if (!eligible_geometry()) { __real_F_140001e70(cpu); return; }
    aw_geometry_write_triangle(reinterpret_cast<const float*>(cpu->rcx),
        reinterpret_cast<void*>(cpu->rdx), static_cast<std::int32_t>(cpu->r8),
        static_cast<std::int32_t>(cpu->r9), integer(cpu, 0x28), integer(cpu, 0x30),
        integer(cpu, 0x38), integer(cpu, 0x40), integer(cpu, 0x50));
    cpu->rax = 0;
    cpu->rcx = static_cast<std::uint32_t>(integer(cpu, 0x50));
    cpu->rsp += 8;
}

extern "C" void __wrap_F_140002060(CPU* cpu) {
    auto* geometry = eligible_geometry();
    if (!geometry || cpu->rcx != reinterpret_cast<std::uintptr_t>(geometry) + 0x8a0080) {
        __real_F_140002060(cpu); return;
    }
    // The original step vectors are mutable game globals, not constants.
    std::memcpy(aw_geometry_step_a, reinterpret_cast<const void*>(0x1420db660ull), 16);
    std::memcpy(aw_geometry_step_b, reinterpret_cast<const void*>(0x1420db670ull), 16);
    cpu->rax = reinterpret_cast<std::uintptr_t>(aw_geometry_emit(geometry,
        static_cast<std::int32_t>(cpu->rdx), static_cast<std::int32_t>(cpu->r8),
        cpu->xmm[3].f[0], scalar(cpu, 0x28), scalar(cpu, 0x30), scalar(cpu, 0x38),
        scalar(cpu, 0x40), scalar(cpu, 0x48), scalar(cpu, 0x50), scalar(cpu, 0x58)));
    cpu->rsp += 8;
}

extern "C" void __wrap_F_140002210(CPU* cpu) {
    auto* geometry = eligible_geometry();
    if (!geometry || cpu->rcx != reinterpret_cast<std::uintptr_t>(geometry) ||
        (cpu->mxcsr & 0x6000u) != 0) {
        __real_F_140002210(cpu); return;
    }
    const auto selector = static_cast<std::int8_t>(rd8(cpu->rsp + 0x50));
    if (selector < 0) {
        __real_F_140002210(cpu); return;
    }
    aw_geometry_emit_rotated(geometry, cpu->xmm[1].f[0], cpu->xmm[2].f[0],
        cpu->xmm[3].f[0], scalar(cpu, 0x28), scalar(cpu, 0x30), scalar(cpu, 0x38),
        scalar(cpu, 0x40), scalar(cpu, 0x48), selector);
    cpu->rsp += 8;
}

extern "C" void __wrap_F_140018fa0(CPU* cpu) {
    auto* geometry = eligible_geometry();
    if (!geometry || (cpu->mxcsr & 0x6000u) != 0) { __real_F_140018fa0(cpu); return; }
    animalwell::emit_radial_geometry(geometry, static_cast<std::int32_t>(cpu->rcx),
        static_cast<std::int32_t>(cpu->rdx), static_cast<std::int32_t>(cpu->r8),
        static_cast<std::int32_t>(cpu->r9));
    cpu->rsp += 8;
}
