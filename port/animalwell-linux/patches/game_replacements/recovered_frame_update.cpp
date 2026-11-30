#include "animalwell/frame_update.hpp"
#include "animalwell/geometry_primitives.h"
#include "animalwell/render_state.h"
#include "game_platform.hpp"
#include "game_renderer.hpp"
#include "cpu.h"
extern "C" {
#include "funcs.h"
}
#include <cstring>
#include <cstdlib>

namespace {
using namespace animalwell;
struct Calls {
    CPU& caller;
    CPU cpu;
    explicit Calls(CPU& source):caller(source),cpu(source) {}
    CPU& args(std::uint64_t arg0=0,std::uint64_t arg1=0,std::uint64_t arg2=0,std::uint64_t arg3=0) {
        cpu=caller;
        // Match the original frame's nested-call stack, below its range scratch.
        cpu.rsp=caller.rsp-0x1c0;
        wr64(cpu.rsp,0);
        cpu.rcx=arg0;cpu.rdx=arg1;cpu.r8=arg2;cpu.r9=arg3;
        return cpu;
    }
    std::uint64_t run(gfn fn) { fn(&cpu); return cpu.rax; }
    std::uint64_t platform(std::size_t offset) {
        if(!aw_platform_call(&cpu,offset))std::abort();
        return cpu.rax;
    }
    static AwGeometryState& geometry() {
        return *reinterpret_cast<AwGeometryState*>(rd64(0x142be1e20ull));
    }
};
Calls& calls(void* u){return *static_cast<Calls*>(u);}
std::uintptr_t pointer(const void* p){return reinterpret_cast<std::uintptr_t>(p);}
void* current(void*){return reinterpret_cast<void*>(rd64(0x142d285f8ull));}
void publish(void*,void* p){wr64(0x142d285f8ull,pointer(p));}
std::uint8_t poll(void* u){auto& c=calls(u);c.args();return static_cast<std::uint8_t>(c.platform(0x128));}
void position(void* u,float x,float y){auto& c=calls(u);auto& p=c.args();p.xmm[0].f[0]=x;p.xmm[1].f[0]=y;c.platform(0xd0);}
FrameInputApi input(void* u){return {u,poll,position};}
void volume(void* u,std::uintptr_t h,float f){auto& c=calls(u);c.args(h).xmm[1].f[0]=f;c.platform(0x58);}
void bus(void* u,std::uint32_t id,float f){auto& c=calls(u);c.args(id).xmm[1].f[0]=f;c.platform(0x80);}
FrameAudioApi audio(void* u){return {u,volume,bus};}
std::uint32_t sample(void* u){auto& c=calls(u);c.args();return static_cast<std::uint32_t>(c.run(F_1400644c0));}
void apply(void* u,std::uint32_t v){auto& c=calls(u);c.args(v);c.run(F_14006e310);}
void voice0(void* u,std::uintptr_t h,float f){auto& c=calls(u);c.args(h).xmm[1].f[0]=f;c.run(F_140071510);}
void voice1(void* u,std::uintptr_t h,float f,float g){auto& c=calls(u);auto& p=c.args(h);p.xmm[1].f[0]=f;p.xmm[2].f[0]=g;c.run(F_140071540);}
std::uint32_t room(void* u){auto& c=calls(u);c.args();return static_cast<std::uint32_t>(c.run(F_140017a50));}
void mode(void* u,std::uint32_t n,void* p){
    constexpr gfn functions[]{F_140051380,F_140051f00,F_140050de0,F_14004fdb0,F_140040e10};
    auto& c=calls(u);c.args(pointer(p));c.run(functions[n-1]);
}
std::uint8_t query(void* u,FrameInputQuery q){
    constexpr gfn functions[]{F_14006d800,F_14006d880,F_14006d940,F_14006d9c0,F_14006d540,F_14006d5c0,F_14006d640,F_14006d6c0};
    auto& c=calls(u);c.args();return static_cast<std::uint8_t>(c.run(functions[static_cast<unsigned>(q)]));
}
void achievement(void* u,std::uint32_t id,const char* name){auto& c=calls(u);c.args(id,pointer(name));c.platform(0x268);}
void logical(void*,std::array<std::uint32_t,4>& out){std::memcpy(out.data(),reinterpret_cast<const std::byte*>(&Calls::geometry())+0x89ffb0,8);}
void reset(void* u,void* p){auto& c=calls(u);c.args(pointer(p));c.run(F_14009a6c0);}
std::uint16_t read_value(void* u,void* p){auto& c=calls(u);c.args(pointer(p));return static_cast<std::uint16_t>(c.run(F_14009a7e0));}
std::uint8_t mouse_query(void* u){auto& c=calls(u);c.args();return static_cast<std::uint8_t>(c.run(F_14001b790));}
std::uint16_t read16(void* u,void* p){auto& c=calls(u);c.args(pointer(p));return static_cast<std::uint16_t>(c.run(F_1401016e0));}
void update(void* u,void* p,bool a,bool b,bool d){auto& c=calls(u);c.args(pointer(p),a,b,d);c.run(F_140071b60);}
std::uint32_t backdrop(void* u,std::uint32_t id){auto& c=calls(u);c.args(id);return static_cast<std::uint32_t>(c.run(F_140017cb0));}
std::uint32_t lighting(void* u,std::uint32_t id){auto& c=calls(u);c.args(id);return static_cast<std::uint32_t>(c.run(F_140017d70));}
const std::uint32_t* palette(void* u,std::uint32_t id){auto& c=calls(u);c.args(id);return reinterpret_cast<const std::uint32_t*>(c.run(F_140017d40));}
const std::uint8_t* unlock(void* u,std::uint32_t id,const char* key){auto& c=calls(u);c.args(id,pointer(key));return reinterpret_cast<const std::uint8_t*>(c.run(F_14001aa40));}
void asset0(void* u,std::uint8_t a,std::uint32_t b,std::uint32_t d){auto& c=calls(u);c.args(a,b,d);c.run(F_1400754b0);}
std::uintptr_t asset1(void* u,std::uint32_t a,std::uint32_t b){auto& c=calls(u);c.args(a,b);return c.run(F_140074ae0);}
std::uint8_t predicate(void* u,const void* a,const void* b){auto& c=calls(u);c.args(pointer(a),pointer(b));return static_cast<std::uint8_t>(c.run(F_140074e70));}
std::int32_t flag(void* u){auto& c=calls(u);c.args();return static_cast<std::int32_t>(c.run(F_140076270));}
float scalar(void* u,std::uint32_t index){
    constexpr gfn functions[]{F_140074630,F_140074620,F_140074610,F_140074600};
    auto& c=calls(u);c.args();c.run(functions[index]);return c.cpu.xmm[0].f[0];
}
std::uint8_t water(void* u,std::uint32_t id){auto& c=calls(u);c.args(id);return static_cast<std::uint8_t>(c.run(F_14001a010));}
void drawable(void*,std::int32_t* out){std::memcpy(out,reinterpret_cast<const std::byte*>(&Calls::geometry())+0x89ffa8,8);}
float remainder(void* u,float a,float b){auto& c=calls(u);auto& p=c.args();p.xmm[0].f[0]=a;p.xmm[1].f[0]=b;c.run(F_1401231d0);return p.xmm[0].f[0];}
const std::int16_t* rectangle(void* u,std::uint16_t id){auto& c=calls(u);c.args(id);return reinterpret_cast<const std::int16_t*>(c.run(F_14001a420));}
std::array<float,4> reciprocal(float width,float height){
#if defined(__i386__) || defined(__x86_64__)
    return frame_reciprocal_estimate_x86(width,height);
#else
    return frame_reciprocal_estimate_reference(width,height);
#endif
}
void* gpu_context(void*){return reinterpret_cast<std::byte*>(&Calls::geometry())+0x158;}
void upload(void* u,void*,std::uintptr_t h,const void* data,std::uint32_t n){auto& c=calls(u);c.args(h,pointer(data),n);if(!aw_render_call(&c.cpu,0x1f0))std::abort();}
void bin(void*,std::uint32_t n){aw_render_bin_set(&Calls::geometry(),static_cast<std::int32_t>(n));}
std::uint32_t count(void*,std::uint32_t n){return Calls::geometry().counts[n];}
void light(void* u,const void* p){auto& c=calls(u);c.args(pointer(p));c.run(F_140052100);}
float sine(void* u,float a){auto& c=calls(u);auto& p=c.args();p.xmm[0].f[0]=a;c.run(F_140127e00);return p.xmm[0].f[0];}
double cosine(void* u,double a){auto& c=calls(u);auto& p=c.args();p.xmm[0].d[0]=a;c.run(F_1401219b0);return p.xmm[0].d[0];}
std::uintptr_t background(void* u,std::int32_t id){auto& c=calls(u);c.args(static_cast<std::uint32_t>(id));return c.run(F_140017c90);}
void render(void* u,void* renderer,const FrameInputs& in){
    auto& c=calls(u);auto& p=c.args(pointer(renderer),0,static_cast<std::uint32_t>(in.scene_mode),static_cast<std::uint32_t>(in.secondary_mode));
    p.xmm[1].u[0]=0x3c888889;
    wr8(p.rsp+40,in.draw_map);wr8(p.rsp+48,in.filtered_presentation);
    wr64(p.rsp+56,in.light_ranges);wr64(p.rsp+64,in.incoming_texture);wr8(p.rsp+72,in.effects);
    c.run(F_140104830);
}
}

extern "C" void F_140060a00(CPU* c){
    Calls calls(*c);
    FrameUpdateStateCallbacks state{};
    state.user=&calls;state.set_current_scene=publish;state.current_scene=current;
    state.input_context=input;state.audio_context=audio;state.sample_644c0=sample;
    state.apply_6e310=apply;state.voice_71510=voice0;state.voice_71540=voice1;
    state.current_room=room;state.update_mode=mode;state.input_query=query;
    state.achievement_names=reinterpret_cast<const char* const*>(0x14209c550ull);
    state.achievement=achievement;state.logical_size=logical;state.reset_9a6c0=reset;
    state.read_9a7e0=read_value;state.query_1b790=mouse_query;state.read_1016e0=read16;
    state.update_71b60=update;state.backdrop=backdrop;state.lighting=lighting;
    state.palette=palette;state.unlock_asset=unlock;state.asset_754b0=asset0;state.asset_74ae0=asset1;
    const FrameUniformCallbacks uniforms{&calls,current,predicate,flag,scalar,water,drawable,remainder};
    const FrameAtlasCallbacks atlas{&calls,current,rectangle,reciprocal,gpu_context,upload};
    const FrameLightCallbacks lights{&calls,bin,count,light};
    const FrameDispatchCallbacks dispatch{&calls,current,sine,remainder,cosine,background,render};
    FrameLightRanges scratch;
    auto* guest_scratch=reinterpret_cast<void*>(c->rsp-0x168);
    std::memcpy(scratch.data(),guest_scratch,sizeof(scratch));
    update_frame({state,uniforms,atlas,lights,dispatch},reinterpret_cast<void*>(c->rcx),
                 reinterpret_cast<std::uint8_t*>(0x142cd83f0ull),scratch);
    std::memcpy(guest_scratch,scratch.data(),sizeof(scratch));
    c->rsp+=8;
}
