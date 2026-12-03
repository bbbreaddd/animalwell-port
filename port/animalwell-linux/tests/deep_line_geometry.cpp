#include "animalwell/geometry_primitives.h"
#include "handheld_profile.hpp"
#include <cmath>
extern "C" {
#include "cpu.h"
}
#include <algorithm>
#include <array>
#include <bit>
#include <cfenv>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <limits>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>
#include <sys/mman.h>
#include <vector>
#include <xmmintrin.h>


extern "C" void __wrap_F_140001ef0(CPU*);
extern "C" void deep_translated_line(CPU*);
namespace { bool enabled = true, readable = true; unsigned fallbacks = 0; }
namespace aw {
bool readable_profile_active() { return enabled && readable; }
HandheldProfile handheld_profile() { return enabled ? HandheldProfile::handheld : HandheldProfile::canonical; }
}
extern "C" void __real_F_140001ef0(CPU* c) { ++fallbacks; deep_translated_line(c); }
extern "C" double sse_round(CPU* c, double value) {
    switch ((c->mxcsr >> 13) & 3) {
    case 0: return std::nearbyint(value);
    case 1: return std::floor(value);
    case 2: return std::ceil(value);
    default: return std::trunc(value);
    }
}
namespace {
constexpr std::size_t arena_offset = 0x8a0080, arena_bytes = 300 * 0x2080;
using Original = std::uint64_t (__attribute__((ms_abi)) *)(AwGeometryState*,
    std::int32_t,std::int32_t,std::int32_t,std::int32_t,std::int32_t,std::int32_t);
void require(bool v, const char* why) { if (!v) throw std::runtime_error(why); }
void* mapping(std::uintptr_t address, std::size_t length, int protection) {
    auto* p = mmap(reinterpret_cast<void*>(address),length,protection,
                   MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0);
    if (p == MAP_FAILED) throw std::runtime_error("fixed oracle address unavailable");
    return p;
}
struct Snapshot {
    CPU cpu;
    std::array<unsigned char,4096> stack;
    std::vector<unsigned char> arena, metadata;
};
struct Fixture {
    std::unique_ptr<AwGeometryState> state = std::make_unique<AwGeometryState>();
    alignas(16) std::array<unsigned char,4096> stack;
    CPU input;
    std::int32_t x0 = 0, y0 = 0, x1 = 0, y1 = 0, bin = 0, color = 0;
    float ox = 0, oy = 0;
    int existing = -1, allocated = 0;
    std::uint32_t guest_mxcsr = 0x1f80;
    Fixture() { *reinterpret_cast<AwGeometryState**>(0x142be1e20ull) = state.get(); }
    void reset() {
        std::memset(reinterpret_cast<unsigned char*>(state.get())+arena_offset,0xa5,arena_bytes);
        std::memset(state->heads,0,sizeof(AwGeometryState)-offsetof(AwGeometryState,heads));
        auto* tables = aw_geometry_quad_tables(state.get());
        std::memset(tables,0,sizeof *tables);
        tables->offset_index = 3; tables->offsets[3] = {ox,oy};
        state->allocated_blocks = allocated; state->peak_blocks = 2;
        state->counts[bin] = 18;
        if (existing >= 0) {
            auto* block = reinterpret_cast<AwVertexBlock*>(reinterpret_cast<unsigned char*>(state.get())+arena_offset);
            state->heads[bin] = state->tails[bin] = block;
            block->used_bytes = existing; block->next = nullptr;
            state->allocated_blocks = std::max(1,allocated);
        }
        std::memset(&input,0x57,sizeof input);
        std::memset(stack.data(),0x6b,stack.size());
        input.rcx = reinterpret_cast<std::uintptr_t>(state.get());
        input.rdx = std::bit_cast<std::uint32_t>(x0);
        input.r8 = std::bit_cast<std::uint32_t>(y0);
        input.r9 = std::bit_cast<std::uint32_t>(x1);
        input.rsp = reinterpret_cast<std::uintptr_t>(stack.data()+2048);
        input.mxcsr = guest_mxcsr;
        wrs32(input.rsp+0x28,std::bit_cast<std::uint32_t>(y1));
        wrs32(input.rsp+0x30,bin); wrs32(input.rsp+0x38,std::bit_cast<std::uint32_t>(color));
        wrs64(input.rsp,0x1400189e8ull);
    }
    Snapshot snapshot() const {
        const auto* bytes = reinterpret_cast<const unsigned char*>(state.get());
        return {input,stack,{bytes+arena_offset,bytes+arena_offset+arena_bytes},
            {bytes+offsetof(AwGeometryState,heads),bytes+sizeof(AwGeometryState)}};
    }
    void compare_memory(const Snapshot& expected) const {
        const auto* bytes = reinterpret_cast<const unsigned char*>(state.get());
        require(std::memcmp(expected.arena.data(),bytes+arena_offset,arena_bytes)==0,"vertex arena differs");
        require(std::memcmp(expected.metadata.data(),state->heads,expected.metadata.size())==0,"allocator metadata differs");
    }
    void check(Original original, bool expect_native) {
        reset();
        const auto result = original(state.get(),x0,y0,x1,y1,bin,color);
        require(result == 0,"original RAX is not zero");
        auto reference = snapshot();
        reset(); deep_translated_line(&input); compare_memory(reference);
        reference = snapshot();
        reset(); fallbacks = 0; __wrap_F_140001ef0(&input); compare_memory(reference);
        require(std::memcmp(&reference.cpu,&input,sizeof input)==0,"guest CPU state differs");
        require(reference.stack == stack,"guest stack bytes differ");
        require(fallbacks == unsigned(!expect_native),"unexpected native/fallback path");
    }
    void fallback_check() {
        reset(); deep_translated_line(&input); const auto reference = snapshot();
        reset(); fallbacks = 0; __wrap_F_140001ef0(&input); compare_memory(reference);
        require(std::memcmp(&reference.cpu,&input,sizeof input)==0,"fallback guest CPU state differs");
        require(reference.stack == stack && fallbacks==1,"fallback stack/path differs");
    }
};
}
int main(int argc, char** argv) {
    try {
        require(argc==2,"usage: deep-line-test extracted-original-leaf.bin");
        auto* code = static_cast<unsigned char*>(mapping(0x140001000,8192,PROT_READ|PROT_WRITE));
        std::ifstream input(argv[1],std::ios::binary);
        std::vector<char> body((std::istreambuf_iterator<char>(input)),{});
        require(body.size()==354,"wrong original leaf size");
        std::memcpy(code+0xef0,body.data(),body.size());
        require(mprotect(code,8192,PROT_READ|PROT_EXEC)==0,"cannot protect original leaf");
        mapping(0x142098000,4096,PROT_READ|PROT_WRITE);
        *reinterpret_cast<float*>(0x142098fa4ull)=0.5f;
        require(mprotect(reinterpret_cast<void*>(0x142098000ull),4096,PROT_READ)==0,"cannot protect constant");
        mapping(0x142be1000,4096,PROT_READ|PROT_WRITE);
        auto original = reinterpret_cast<Original>(code + 0xef0);
        // Treat the executable mapping as an external function, not a compiler-known address.
        asm volatile("" : "+r"(original));
        std::fesetround(FE_TONEAREST); _mm_setcsr(0x1f80);
        Fixture fixture;
        std::mt19937 random(0x1ef0);
        const float offsets[] = {0.0f,-0.0f,0.5f,-0.5f,1.5f,-1.5f,2.5f,-2.5f,
            319.5f,-179.5f,-2147483648.0f,2147483520.0f};
        for (unsigned test=0;test<768;++test) {
            fixture.x0=std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(random())); fixture.y0=std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(random()));
            fixture.x1=std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(random())); fixture.y1=std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(random()));
            fixture.bin=test%53; fixture.color=std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(random()));
            fixture.ox=offsets[test%std::size(offsets)]; fixture.oy=offsets[(test/7)%std::size(offsets)];
            fixture.existing = std::array<int,4>{-1,0,8128,8160}[test%4];
            fixture.allocated = test%17 == 0 ? 299 : 0;
            fixture.check(original,true);
        }
        std::cout << "PASS 768 original-x86 vs translated vs native cases: complete arena/allocator bytes, full guest CPU and stack\n";
        readable=false;
        for (unsigned i=0;i<64;++i) {
            fixture.x0=std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(random()));
            fixture.x1=std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(random()));
            fixture.ox=offsets[i%std::size(offsets)];
            fixture.check(original,true);
        }
        readable=true;
        std::cout << "PASS 64 additional handheld Best cases with identical CPU, stack, allocator and vertices\n";
        fixture.ox=0.5f; fixture.oy=-1.5f; fixture.existing=0; fixture.allocated=1;
        for (unsigned mode=1;mode<4;++mode) { fixture.guest_mxcsr=0x1f80|(mode<<13); fixture.fallback_check(); }
        fixture.guest_mxcsr=0x1f80;
        for (float bad : {std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity(),2147483648.0f}) {
            fixture.ox=bad; fixture.fallback_check();
        }
        fixture.ox=0.5f;
        enabled=false; fixture.fallback_check(); enabled=true;
        std::fesetround(FE_DOWNWARD); fixture.fallback_check(); std::fesetround(FE_TONEAREST);
        std::cout << "PASS guest/host rounding, invalid offset and canonical-profile fallback contracts\n";
    } catch (const std::exception& error) { std::cerr << "FAIL " << error.what() << '\n'; return 1; }
}
