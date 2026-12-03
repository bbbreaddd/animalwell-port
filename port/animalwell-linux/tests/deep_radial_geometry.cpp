#include "animalwell/radial_geometry.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cfenv>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iostream>
#include <memory>
#include <random>
#include <stdexcept>
#include <sys/mman.h>
#include <vector>
#include <xmmintrin.h>
#ifdef AW_TEST_NOTE_CALLER
#include "handheld_profile.hpp"
extern "C" {
#include "cpu.h"
void F_14003b1e0(CPU*);
void __real_F_140018fa0(CPU*);
void __wrap_F_140018fa0(CPU*);
void deep_sprite_original(CPU*);
}
namespace {
bool bridge_enabled=false;
aw::HandheldProfile profile=aw::HandheldProfile::canonical;
bool quality_best=false;
std::vector<std::array<std::uint64_t,7>> sprites;
}
namespace aw {
HandheldProfile handheld_profile() {return profile;}
bool readable_profile_active() {return profile==HandheldProfile::handheld && !quality_best;}
}
extern "C" void F_140018fa0(CPU* cpu) {
    if (bridge_enabled) __wrap_F_140018fa0(cpu); else __real_F_140018fa0(cpu);
}
extern "C" void F_140121f30(CPU* cpu) {cpu->xmm[0].f[0]=std::cos(cpu->xmm[0].f[0]);cpu->rsp+=8;}
extern "C" void F_140127e00(CPU* cpu) {cpu->xmm[0].f[0]=std::sin(cpu->xmm[0].f[0]);cpu->rsp+=8;}
extern "C" double sse_round(CPU* cpu,double value) {
    switch ((cpu->mxcsr>>13)&3) {
    case 1:return std::floor(value);
    case 2:return std::ceil(value);
    case 3:return std::trunc(value);
    default:return std::nearbyint(value);
    }
}
extern "C" void F_14006ae40(CPU* cpu) {
    // Sprite id is consumed as uint16 by F_14001a6a0; upper DX bits are dead.
    auto* state=reinterpret_cast<AwGeometryState*>(rd64(0x142be1e20ull));
    const auto* tables=aw_geometry_quad_tables(state);
    sprites.push_back({cpu->rcx,std::uint16_t(cpu->rdx),std::uint32_t(cpu->r8),
        std::uint8_t(cpu->r9),rd8(cpu->rsp+0x28),rd8(cpu->rsp+0x30),
        std::uint32_t(tables->bins[tables->bin_index])});
    deep_sprite_original(cpu);
}
#endif

namespace {
using OriginalRadial = void (__attribute__((ms_abi)) *)(std::int32_t, std::int32_t,
                                                       std::int32_t, std::int32_t);
using OriginalFloat = void (__attribute__((ms_abi)) *)(std::uint64_t, std::int32_t);
using OriginalMath = float (__attribute__((ms_abi)) *)(float);
constexpr std::size_t arena_offset = 0x8a0080, arena_bytes = 300 * 0x2080;
void require(bool value, const char* reason) { if (!value) throw std::runtime_error(reason); }
template<class T> T read(std::ifstream& stream) {
    T value; stream.read(reinterpret_cast<char*>(&value), sizeof value);
    require(bool(stream), "truncated oracle file"); return value;
}
void map_oracle(const char* path) {
    std::ifstream stream(path, std::ios::binary);
    const auto count = read<std::uint32_t>(stream);
    for (unsigned i=0; i<count; ++i) {
        const auto address = read<std::uint64_t>(stream);
        const auto size = read<std::uint32_t>(stream);
        const auto protection = read<std::uint32_t>(stream);
        auto* memory = mmap(reinterpret_cast<void*>(address),size,PROT_READ|PROT_WRITE,
            MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0);
        require(memory != MAP_FAILED,"fixed oracle address unavailable");
        stream.read(static_cast<char*>(memory),size);
        require(bool(stream),"truncated oracle image");
        require(mprotect(memory,size,static_cast<int>(protection))==0,"oracle protection failed");
    }
}
struct Fixture {
    std::unique_ptr<AwGeometryState> state = std::make_unique<AwGeometryState>();
    std::int32_t x=0,y=0,rx=0,ry=0,bin=0,color=0;
    unsigned slot=0,allocated=0;
    int existing=-1;
    float ox=0,oy=0;
    Fixture() { *reinterpret_cast<AwGeometryState**>(0x142be1e20ull)=state.get(); }
    void reset() {
        auto* bytes = reinterpret_cast<unsigned char*>(state.get());
        std::memset(bytes+arena_offset,0xa5,arena_bytes);
        std::memset(state->heads,0,sizeof(AwGeometryState)-offsetof(AwGeometryState,heads));
        auto* tables = aw_geometry_quad_tables(state.get());
        std::memset(tables,0,sizeof *tables);
        tables->bin_index=slot; tables->attribute_index=slot; tables->offset_index=slot;
        tables->bins[slot]=bin; tables->attributes[slot]=color; tables->offsets[slot]={ox,oy};
        state->allocated_blocks=allocated; state->peak_blocks=allocated;
        if (existing>=0) {
            auto* block=reinterpret_cast<AwVertexBlock*>(bytes+arena_offset);
            state->heads[bin]=state->tails[bin]=block;
            block->used_bytes=existing; block->next=nullptr;
            state->allocated_blocks=std::max(1u,allocated);
            state->counts[bin]=static_cast<unsigned>(existing/32);
        }
    }
    std::vector<unsigned char> snapshot() const {
        const auto* bytes=reinterpret_cast<const unsigned char*>(state.get());
        return {bytes,bytes+sizeof *state};
    }
    void compare(const std::vector<unsigned char>& expected) const {
        const auto* actual=reinterpret_cast<const unsigned char*>(state.get());
        if (std::memcmp(expected.data(),actual,expected.size())!=0) {
            const auto at=std::mismatch(expected.begin(),expected.end(),actual).first-expected.begin();
            std::cerr<<"first differing context byte 0x"<<std::hex<<at<<std::dec<<'\n';
            throw std::runtime_error("original/native complete context bytes differ");
        }
    }
    void check(OriginalRadial original) {
        reset(); original(x,y,rx,ry); const auto expected=snapshot();
        reset(); animalwell::emit_radial_geometry(state.get(),x,y,rx,ry); compare(expected);
    }
    void check_float(OriginalFloat original,float fx,float fy) {
        const auto packed=std::uint64_t(std::bit_cast<std::uint32_t>(fx))|
            (std::uint64_t(std::bit_cast<std::uint32_t>(fy))<<32);
        reset(); original(packed,rx); const auto expected=snapshot();
        reset(); animalwell::emit_radial_geometry(state.get(),fx,fy,rx); compare(expected);
    }
};
std::vector<unsigned char> consumed_vertices(AwGeometryState* state,unsigned bin,bool visible_only) {
    std::vector<unsigned char> result;
    std::vector<unsigned char> raw;
    for (const auto* block=state->heads[bin];block;block=block->next)
        raw.insert(raw.end(),block->vertices,block->vertices+block->used_bytes);
    require(raw.size()%96==0,"triangle bin is malformed");
    for (std::size_t at=0;at<raw.size();at+=96) {
        std::uint32_t color=0;
        for (unsigned v=0;v<3;++v) {
            std::uint32_t c;std::memcpy(&c,raw.data()+at+v*32+16,4);color|=c;
        }
        if (visible_only && !color) continue;
        for (unsigned v=0;v<3;++v) result.insert(result.end(),raw.begin()+at+v*32,raw.begin()+at+v*32+20);
    }
    return result;
}
void check_marker() {
    Fixture f;f.bin=34;f.slot=3;f.rx=INT_MIN;f.ry=INT_MIN;
    for (unsigned scenario=0;scenario<6;++scenario) {
        std::vector<unsigned char> expected;
        for (bool collapse:{false,true}) {
            f.reset();auto* tables=aw_geometry_quad_tables(f.state.get());
            for (unsigned i=0;i<64;++i) {
                const bool live=scenario==1?i==31:scenario==2?(i==0 || i==63):
                    scenario==3?i%3==1:scenario==4?true:scenario==5?i==0:false;
                tables->attributes[f.slot]=live?static_cast<std::int32_t>(0xa04080f0u):0;
                if (!collapse || !animalwell::collapse_zero_radial_geometry(f.state.get()))
                    animalwell::emit_radial_geometry(f.state.get(),80+int(i),60,live?int(i+1):INT_MIN,live?29:INT_MIN);
            }
            require(f.state->counts[34]>0,"logical nonempty condition changed");
            const auto visible=consumed_vertices(f.state.get(),34,true);
            if (!collapse) expected=visible; else require(visible==expected,"live mixed-fan vertices changed");
            if (collapse && scenario==0) {
                require(f.state->counts[34]==3 && f.state->allocated_blocks==1,"zero history was not collapsed to one marker");
                const auto marker=consumed_vertices(f.state.get(),34,false);
                require(marker.size()==60 && std::all_of(marker.begin(),marker.end(),[](unsigned char c){return c==0;}),
                        "marker is not an all-zero degenerate triangle");
            }
            // Later-bin packing must use the reduced physical byte/vertex count.
            tables->bins[f.slot]=40;tables->attributes[f.slot]=static_cast<std::int32_t>(0xffffffffu);
            animalwell::emit_radial_geometry(f.state.get(),33,44,8,9);
            std::vector<unsigned char> packed(200000);
            const auto total=aw_pack_geometry(f.state.get(),packed.data(),32);
            require(total==f.state->counts[34]+72 && f.state->starts[40]==f.state->counts[34],"packed starts/counts disagree");
            const auto bin40=consumed_vertices(f.state.get(),40,false);
            for (unsigned v=0;v<72;++v)
                require(std::memcmp(packed.data()+f.state->starts[40]*32+v*32,bin40.data()+v*20,20)==0,
                        "later packed geometry changed");
        }
    }
    auto rejects=[&] { const auto before=f.snapshot();require(!animalwell::collapse_zero_radial_geometry(f.state.get()),"unsafe marker accepted");f.compare(before); };
    f.reset();auto* tables=aw_geometry_quad_tables(f.state.get());
    for (float invalid:{INFINITY,-INFINITY,NAN,2147483648.0f}) {
        tables->offsets[f.slot].x=invalid;rejects();
    }
    tables->offsets[f.slot].x=0;
    for (int bad:{-1,8}) {tables->bin_index=bad;rejects();}tables->bin_index=f.slot;
    tables->attributes[f.slot]=1;rejects();tables->attributes[f.slot]=0;
    tables->bins[f.slot]=33;rejects();tables->bins[f.slot]=34;
    f.state->allocated_blocks=300;rejects();f.state->allocated_blocks=0;
    f.state->counts[34]=3;rejects();f.state->counts[34]=0;
    std::fesetround(FE_DOWNWARD);rejects();std::fesetround(FE_TONEAREST);
    f.existing=5952;f.allocated=300;f.reset();rejects(); // marker fits, original full fan does not
    f.existing=5856;f.reset();require(animalwell::collapse_zero_radial_geometry(f.state.get()),"valid existing tail rejected");
    f.existing=-1;f.allocated=299;f.reset();require(animalwell::collapse_zero_radial_geometry(f.state.get()),"last valid arena block rejected");
    std::cout<<"PASS 6 zero/live mixed-history sequences, logical-nonempty preservation, packed starts and mutation-free guard fallbacks\n";
}
#ifdef AW_TEST_NOTE_CALLER
void check_note_caller() {
    Fixture f;f.bin=2;f.slot=0;
    std::array<unsigned char,0x400> history;
    std::vector<unsigned char> scene(0x93610),atlas(196*10);
    *reinterpret_cast<void**>(0x142d285f8ull)=scene.data();
    const std::int16_t sprite[]={1,2,4,6,0};std::memcpy(atlas.data()+195*10,sprite,sizeof sprite);
    alignas(16) std::array<unsigned char,8192> stack;
    CPU initial{};
    std::memset(&initial,0x57,sizeof initial);initial.mxcsr=0x1f80;
    initial.rcx=reinterpret_cast<std::uintptr_t>(history.data());
    initial.rsp=reinterpret_cast<std::uintptr_t>(stack.data()+4096);
    unsigned cases=0;
    for (unsigned mode=0;mode<3;++mode) for (unsigned scenario=0;scenario<8;++scenario) {
        profile=mode?aw::HandheldProfile::handheld:aw::HandheldProfile::canonical;quality_best=mode==2;
        std::fill(history.begin(),history.end(),6);
        constexpr std::uint32_t tick=1000;std::memcpy(scene.data()+0x9360c,&tick,4);
        if (scenario==7) std::fill(history.begin(),history.end(),0);
        else for (unsigned note=0;note<64;++note) {
            const bool active=scenario==1?note==31:scenario==2?(note==0 || note==63):
                scenario==3?note%3==1:scenario==4?true:scenario==5?note==63:scenario==6?note==0:false;
            if (active) {
                const float x=70+float(note),y=60;const std::uint32_t timestamp=tick-(note*7)%149;
                std::memcpy(history.data()+note*16,&x,4);std::memcpy(history.data()+note*16+4,&y,4);
                std::memcpy(history.data()+note*16+8,&timestamp,4);history[note*16+12]=note%8;
            }
        }
        const auto unchanged_history=history;
        std::array<std::vector<unsigned char>,3> expected_vertices;
        std::vector<std::array<std::uint64_t,7>> expected_sprites;
        AwGeometryQuadTables expected_tables{};bool expected_nonempty=false;CPU reference{};
        for (bool optimized:{false,true}) {
            f.reset();
            *reinterpret_cast<void**>(reinterpret_cast<unsigned char*>(f.state.get())+0x89d068)=atlas.data();
            auto* tables=aw_geometry_quad_tables(f.state.get());tables->offsets[0]={0.5f,-1.5f};
            std::fill(stack.begin(),stack.end(),0x6b);wrs64(initial.rsp,0x140046aa4ull);
            CPU cpu=initial;sprites.clear();bridge_enabled=optimized;F_14003b1e0(&cpu);
            require(history==unchanged_history,"note renderer mutated gameplay history");
            require(cpu.rsp==initial.rsp+8,"note caller stack boundary changed");
            for (auto field:{&CPU::rbx,&CPU::rbp,&CPU::rsi,&CPU::rdi,&CPU::r12,&CPU::r13,&CPU::r14,&CPU::r15})
                require(cpu.*field==initial.*field,"callee-saved integer register changed");
            for (unsigned i=6;i<16;++i) require(std::memcmp(&cpu.xmm[i],&initial.xmm[i],16)==0,"callee-saved vector changed");
            const std::array<std::vector<unsigned char>,3> vertices={
                consumed_vertices(f.state.get(),9,false),consumed_vertices(f.state.get(),31,false),
                consumed_vertices(f.state.get(),34,true)};
            if (!optimized) {
                expected_vertices=vertices;expected_sprites=sprites;expected_tables=*tables;
                expected_nonempty=f.state->counts[34]>0;reference=cpu;
            } else {
                require(vertices==expected_vertices,"note caller live sprite/radial attributes differ");
                require(sprites==expected_sprites,"subsequent sprite arguments differ");
                require(std::memcmp(tables,&expected_tables,sizeof expected_tables)==0,"render stacks differ");
                require((f.state->counts[34]>0)==expected_nonempty,"note caller composition branch changed");
                if (mode==0) require(std::memcmp(&cpu,&reference,sizeof cpu)==0,"canonical CPU state changed");
                if (mode && scenario==0) require(f.state->counts[34]==3,"note call-site optimization missed initialized history");
            }
        }
        ++cases;
    }
    std::cout<<"PASS "<<cases<<" complete translated note-caller cases across canonical/Good/Best; "
                 "history, all live geometry, later sprite arguments, render stacks, callee-saved CPU and return boundary\n";
    // The Best shortcut must not broaden native eligibility to other radial
    // calls, colors, bins or rounding modes. These cases require exact fallback
    // state, including volatile registers and translated stack spill bytes.
    for (unsigned boundary=0;boundary<8;++boundary) {
        profile=boundary==7?aw::HandheldProfile::canonical:aw::HandheldProfile::handheld;
        quality_best=true;f.bin=boundary==6?33:34;f.color=boundary==5?0x12345678:0;
        std::vector<unsigned char> expected_context;CPU reference{};
        std::array<unsigned char,8192> expected_stack;
        for (bool optimized:{false,true}) {
            f.reset();std::fill(stack.begin(),stack.end(),0x6b);
            CPU cpu=initial;cpu.rcx=0;cpu.rdx=0;cpu.r8=0x80000000u;cpu.r9=0x80000000u;
            if (boundary>=1 && boundary<=3) cpu.mxcsr|=boundary<<13;
            wrs64(cpu.rsp,boundary==0?0x140010000ull:0x14003b425ull);
            if (boundary==4) std::fesetround(FE_DOWNWARD);
            if (optimized) __wrap_F_140018fa0(&cpu);else __real_F_140018fa0(&cpu);
            std::fesetround(FE_TONEAREST);
            if (!optimized) {expected_context=f.snapshot();reference=cpu;expected_stack=stack;}
            else {
                f.compare(expected_context);
                require(std::memcmp(&cpu,&reference,sizeof cpu)==0,"Best boundary did not preserve translated CPU");
                require(stack==expected_stack,"Best boundary did not preserve translated spills");
            }
        }
    }
    std::cout<<"PASS 8 actual-bridge fallback cases, including call-site, canonical, bin, color and host/guest rounding boundaries\n";
}
#endif
}
int main(int argc,char** argv) {
    try {
        require(argc==2,"usage: radial-test temporary-oracle.bin"); map_oracle(argv[1]);
        std::fesetround(FE_TONEAREST); _mm_setcsr(0x1f80);
        auto original=reinterpret_cast<OriginalRadial>(0x140018fa0ull);
        auto original_float=reinterpret_cast<OriginalFloat>(0x1400191e0ull);
        auto cosine=reinterpret_cast<OriginalMath>(0x140121f30ull);
        auto sine=reinterpret_cast<OriginalMath>(0x140127e00ull);
        // The mapped instructions are opaque to the optimizer. In particular,
        // do not let GCC propagate a raw integer address through an ms_abi call.
        asm volatile("" : "+r"(original), "+r"(original_float), "+r"(cosine), "+r"(sine));
        constexpr float step=0.261799395084381103515625f;
        float angle=step;
        for (unsigned i=0;i<24;++i) {
            require(std::bit_cast<std::uint32_t>(cosine(angle))==std::bit_cast<std::uint32_t>(std::cos(angle)),
                    "original/native cosine bits differ");
            require(std::bit_cast<std::uint32_t>(sine(angle))==std::bit_cast<std::uint32_t>(std::sin(angle)),
                    "original/native sine bits differ");
            angle+=step;
        }
        std::cout<<"PASS 48 coefficient bit comparisons with original scalar CRT\n";
        Fixture f; std::mt19937 random(0x18fa0);
        const std::int32_t edges[]={0,1,-1,23,-24,16777215,16777216,16777217,-16777217,INT_MIN,INT_MAX};
        const float offsets[]={0.0f,-0.0f,0.5f,-0.5f,1.5f,-1.5f,319.5f,-179.5f,-2147483648.0f,2147483520.0f};
        for (unsigned i=0;i<1024;++i) {
            auto integer=[&] {return std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(random()));};
            f.x=i<256?edges[i%std::size(edges)]:integer();
            f.y=i<256?edges[(i/7)%std::size(edges)]:integer();
            f.rx=i<256?edges[(i/13)%std::size(edges)]:integer(); f.ry=integer();
            f.bin=random()%53; f.color=integer(); f.slot=i%8;
            f.ox=offsets[i%std::size(offsets)]; f.oy=offsets[(i/7)%std::size(offsets)];
            f.existing=std::array<int,4>{-1,0,5888,5920}[i%4]; f.allocated=i%17==0?299:0;
            f.check(original);
        }
        const float values[]={0.0f,-0.0f,0.5f,-1.5f,16777216.0f,-16777216.0f,
            2147483520.0f,2147483648.0f,-2147483648.0f,-2147483904.0f,
            INFINITY,-INFINITY,NAN};
        for (float x:values) for (float y:values) {
            f.rx=edges[random()%std::size(edges)];f.check_float(original_float,x,y);
        }
        std::cout<<"PASS 1024 integer radial and 169 float-wrapper original/native cases; "
                   "85896 complete vertices plus complete context/arena bytes\n";
        check_marker();
#ifdef AW_TEST_NOTE_CALLER
        check_note_caller();
#endif
    } catch (const std::exception& error) { std::cerr<<"FAIL "<<error.what()<<'\n';return 1; }
}
