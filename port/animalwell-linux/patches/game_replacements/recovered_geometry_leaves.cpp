#include "animalwell/shadow_geometry.hpp"
#include "animalwell/geometry_emit.h"
#include "animalwell/geometry_primitives.h"
#include "animalwell/light_environment.hpp"
#include "animalwell/radial_geometry.hpp"
#include "handheld_profile.hpp"
#include "cpu.h"

#include <bit>
#include <cstring>
#include <cfenv>
#include <cmath>

extern "C" void __real_F_140001e70(CPU*);
extern "C" void __real_F_140001ef0(CPU*);
extern "C" void __real_F_140002060(CPU*);
extern "C" void __real_F_140002210(CPU*);
extern "C" void __real_F_140018fa0(CPU*);

namespace {
AwGeometryState* eligible_geometry() {
    if (!aw::readable_profile_active()) return nullptr;
    auto* geometry = reinterpret_cast<AwGeometryState*>(rd64(0x142be1e20ull));
    return geometry;
}
AwGeometryState* line_geometry() {
    if (aw::handheld_profile() != aw::HandheldProfile::handheld) return nullptr;
    return reinterpret_cast<AwGeometryState*>(rd64(0x142be1e20ull));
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

extern "C" void __wrap_F_140001ef0(CPU* cpu) {
    auto* geometry = line_geometry();
    const auto bin = integer(cpu, 0x30);
    if (!geometry || cpu->rcx != reinterpret_cast<std::uintptr_t>(geometry) ||
        (cpu->mxcsr & 0x6000u) != 0 || std::fegetround() != FE_TONEAREST ||
        bin < 0 || bin >= 53) {
        __real_F_140001ef0(cpu); return;
    }
    const auto* tables = aw_geometry_quad_tables(geometry);
    const auto index = tables->offset_index;
    if (index < 0 || index >= 8) { __real_F_140001ef0(cpu); return; }
    const auto translation = tables->offsets[index];
    auto valid_offset = [](float value) {
        return std::isfinite(value) && value >= -2147483648.0f && value < 2147483648.0f;
    };
    if (!valid_offset(translation.x) || !valid_offset(translation.y)) {
        __real_F_140001ef0(cpu); return;
    }
    float offset[4];
    aw_geometry_rounded_offset(geometry, offset);
    auto* output = static_cast<unsigned char*>(aw_geometry_alloc(geometry, bin, 0x40, 2));
    // The original writes through NULL when the arena is full. Preserve that
    // boundary instead of silently dropping geometry on the native path.
    if (!output) { __real_F_140001ef0(cpu); return; }
    const auto y1 = integer(cpu, 0x28), attribute = integer(cpu, 0x38);
    aw_geometry_write_line(offset, output, static_cast<std::int32_t>(cpu->rdx),
        static_cast<std::int32_t>(cpu->r8), static_cast<std::int32_t>(cpu->r9), y1, attribute);
    // Preserve the translated leaf's observable register and stack results.
    wrs64(cpu->rsp - 8, cpu->rsi); wrs64(cpu->rsp - 16, cpu->rdi);
    wrs64(cpu->rsp - 24, cpu->rbp); wrs64(cpu->rsp - 32, cpu->rbx);
    cpu->rax = 0;
    cpu->r10 = static_cast<std::uint32_t>(y1);
    cpu->r11 = static_cast<std::uint32_t>(attribute);
    std::memcpy(&cpu->xmm[0], offset, sizeof offset);
    cpu->xmm[1] = {};
    cpu->xmm[2] = {}; cpu->xmm[2].f[0] = static_cast<float>(y1) + 0.5f;
    std::memcpy(&cpu->xmm[3], output + 0x20, 16);
    cpu->xmm[4] = {}; cpu->xmm[4].f[0] = 0.5f;
    cpu->fn = 0x140001ef0ull;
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
    // This return site is the note renderer, including its tail-call adapter.
    if (aw::handheld_profile() == aw::HandheldProfile::handheld &&
        (cpu->mxcsr & 0x6000u) == 0 && rd64(cpu->rsp) == 0x14003b425ull) {
        auto* notes = reinterpret_cast<AwGeometryState*>(rd64(0x142be1e20ull));
        if (animalwell::collapse_zero_radial_geometry(notes)) {
            cpu->rsp += 8;
            return;
        }
    }
    auto* geometry = eligible_geometry();
    if (!geometry || (cpu->mxcsr & 0x6000u) != 0) { __real_F_140018fa0(cpu); return; }
    animalwell::emit_radial_geometry(geometry, static_cast<std::int32_t>(cpu->rcx),
        static_cast<std::int32_t>(cpu->rdx), static_cast<std::int32_t>(cpu->r8),
        static_cast<std::int32_t>(cpu->r9));
    cpu->rsp += 8;
}

extern "C" void __real_F_140018600(CPU*);
extern "C" void __real_F_140018940(CPU*);
namespace {
animalwell::LightInt2 point(std::uint64_t bits) {return {std::bit_cast<std::int32_t>(std::uint32_t(bits)),std::bit_cast<std::int32_t>(std::uint32_t(bits>>32))};}
AwGeometryState* geometry(CPU* c) {
 if(!aw::readable_profile_active() || (c->mxcsr&0x6000u) || std::fegetround()!=FE_TONEAREST)return nullptr;
 auto* g=reinterpret_cast<AwGeometryState*>(rd64(0x142be1e20ull));if(!g)return nullptr;
 const auto* t=aw_geometry_quad_tables(g);
 if(std::uint32_t(t->bin_index)>=8 || std::uint32_t(t->attribute_index)>=8 || std::uint32_t(t->offset_index)>=8 || std::uint32_t(t->bins[t->bin_index])>=53)return nullptr;
 const auto offset=t->offsets[t->offset_index];
 auto valid=[](float n){return std::isfinite(n)&&n>=-2147483648.0f&&n<2147483648.0f;};
 if(!valid(offset.x)||!valid(offset.y))return nullptr;
 return g;
}
}
extern "C" void __wrap_F_140018600(CPU* c) {
 auto* g=geometry(c);if(!g)return __real_F_140018600(c);
 animalwell::emit_rectangle(*g,point(c->rcx),point(c->rdx));c->rsp+=8;
}
extern "C" void __wrap_F_140018940(CPU* c) {
 auto* g=geometry(c);if(!g)return __real_F_140018940(c);
 animalwell::emit_selected_line(*g,point(c->rcx),point(c->rdx));c->rsp+=8;
}
