#include "handheld_profile.hpp"
#include "animalwell/ambient_particles.hpp"
#include "cpu.h"
extern "C" {
#include "funcs.h"
}
#include <array>
#include <bit>

namespace {
using namespace animalwell;
struct Calls {
    CPU caller,cpu;
    alignas(16) std::array<std::uint64_t,512> stack{};
    explicit Calls(const CPU& entry):caller(entry),cpu(entry) {}
    CPU& arguments() {
        cpu=caller;
        cpu.rsp=reinterpret_cast<std::uintptr_t>(stack.data()+481);
        cpu.stack_lo=reinterpret_cast<std::uintptr_t>(stack.data());
        cpu.stack_hi=cpu.stack_lo+sizeof(stack);
        wr64(cpu.rsp,0);
        return cpu;
    }
};
AmbientParticleServices services(Calls& calls) {
    return {{&calls,+[](void* p) {
        auto& calls=*static_cast<Calls*>(p);
        F_1401274f0(&calls.arguments());
        return std::int32_t(calls.cpu.rax);
    }},&calls,+[](void* p,float angle) {
        auto& calls=*static_cast<Calls*>(p);
        auto& cpu=calls.arguments();cpu.xmm[0].f[0]=angle;
        F_140127e00(&cpu);
        return cpu.xmm[0].f[0];
    }};
}
AwGeometryState& geometry() {
    return *reinterpret_cast<AwGeometryState*>(rd64(0x142be1e20ull));
}
void* scene() {return reinterpret_cast<void*>(rd64(0x142d285f8ull));}
std::int32_t signed_word(std::uint64_t value) {
    return std::bit_cast<std::int32_t>(std::uint32_t(value));
}
}

// Sparse ambient geometry retains every particle update and scalar callback.
extern "C" void __real_F_14002cb90(CPU*);
extern "C" void __wrap_F_14002cb90(CPU* cpu) {
    if(!aw::readable_profile_active()) return __real_F_14002cb90(cpu);

    Calls calls(*cpu);
    draw_glow_particles(services(calls),*reinterpret_cast<GlowParticlePool*>(0x142bed914ull),
        geometry(),scene(),std::uint32_t(cpu->rcx),signed_word(cpu->rdx),signed_word(cpu->r8),true);
    cpu->rsp+=8;
}
extern "C" void __real_F_1400734e0(CPU*);
extern "C" void __wrap_F_1400734e0(CPU* cpu) {
    if(!aw::readable_profile_active()) return __real_F_1400734e0(cpu);

    Calls calls(*cpu);
    draw_atlas_particles(services(calls),*reinterpret_cast<AtlasParticlePool*>(0x142d28600ull),
        geometry(),scene(),std::uint32_t(cpu->rcx),signed_word(cpu->rdx),cpu->xmm[2].f[0],true);
    cpu->rsp+=8;
}
