#include "animalwell/frame_renderer.hpp"
#include "animalwell/geometry_queries.h"
#include "animalwell/light_render.hpp"
#include "animalwell/render_state.h"
#include "animalwell/light_environment.hpp"
#include "animalwell/presentation_queries.hpp"
#include "animalwell/scene_renderer.hpp"
#include "game_renderer.hpp"
#include "handheld_profile.hpp"
#include "readable_scene.hpp"
#include "cpu.h"
#include <array>
#include <bit>
#include <cstddef>
#include <cstdlib>
#include <cstring>

extern "C" void __real_F_140102e10(CPU*);
extern "C" void F_1401025b0(CPU*);
extern "C" void F_140102cc0(CPU*);

namespace {
using namespace animalwell;
bool readable_profile() {
    return aw::readable_profile_active();
}

// Each platform call gets a separate Win64 stack; the translated caller's
// registers and return slot remain owned by its dispatcher.
struct Bridge {
    CPU& caller;
    CPU gpu;
    alignas(16) std::array<std::uint64_t,512> stack{};
    std::uint32_t packed = 0;
    explicit Bridge(CPU& original) : caller(original), gpu(original) {}
    CPU& arguments(std::uintptr_t a=0, std::uintptr_t b=0,
                   std::uintptr_t d=0, std::uintptr_t e=0) {
        gpu = caller;
        gpu.rsp = reinterpret_cast<std::uintptr_t>(stack.data()+481);
        gpu.stack_lo = reinterpret_cast<std::uintptr_t>(stack.data());
        gpu.stack_hi = gpu.stack_lo + sizeof(stack);
        gpu.rcx=a; gpu.rdx=b; gpu.r8=d; gpu.r9=e;
        return gpu;
    }
    std::uintptr_t call(std::size_t offset) {
        if (!aw_render_call(&gpu,offset)) std::abort();
        return gpu.rax;
    }
    AwGeometryState* geometry() const {
        return reinterpret_cast<AwGeometryState*>(rd64(0x142be1e20ull));
    }
};
Bridge& bridge(void* user) { return *static_cast<Bridge*>(user); }

void clear_target(void* u,std::uintptr_t h) { auto& b=bridge(u); b.arguments(h); b.call(0x1a0); }
void target(void* u,std::uintptr_t h) { auto& b=bridge(u); b.arguments(h); b.call(0x1b0); }
void pipeline(void* u,std::uintptr_t h) { auto& b=bridge(u); b.arguments(h); b.call(0x188); }
void state(void* u,std::uint32_t h) { auto& b=bridge(u); b.arguments(h); b.call(0x178); }
void texture(void* u,std::uint32_t slot,std::uintptr_t h,std::uint32_t mode) {
    auto& b=bridge(u); b.arguments(slot,h,mode); b.call(0x1c0);
}
void constant(void* u,std::uint32_t slot,std::uintptr_t h) {
    auto& b=bridge(u); b.arguments(slot,h); b.call(0x200);
}
void fullscreen(void* u) { auto& b=bridge(u); b.arguments(); b.call(0x210); }
void range(void* u,std::uint32_t first,std::uint32_t count) {
    auto& b=bridge(u); b.arguments(first,count); b.call(0x208);
}
void signed_range(void* u,std::int32_t first,std::int32_t count) {
    range(u,static_cast<std::uint32_t>(first),static_cast<std::uint32_t>(count));
}
void viewport(void* u,float x,float y,float w,float h) {
    auto& b=bridge(u); auto& c=b.arguments();
    c.xmm[0].f[0]=x; c.xmm[1].f[0]=y; c.xmm[2].f[0]=w; c.xmm[3].f[0]=h;
    b.call(0x228);
}
std::int32_t count(void* u,std::uint32_t bin) {
    return std::bit_cast<std::int32_t>(bridge(u).geometry()->counts[bin]);
}
std::uint32_t start(void* u,std::uint32_t bin) { return bridge(u).geometry()->starts[bin]; }
std::int32_t signed_start(void* u,std::uint32_t bin) { return std::bit_cast<std::int32_t>(start(u,bin)); }

std::uintptr_t original_scene(void* user, void* renderer, std::uint32_t reset,
                              std::uint32_t update, const SceneLightRange* lights,
                              std::uintptr_t incoming, std::uint8_t effects) {
    auto& c = bridge(user).arguments(reinterpret_cast<std::uintptr_t>(renderer), reset, update);
    wr8(c.rsp + 40, 0);
    wr64(c.rsp + 48, reinterpret_cast<std::uintptr_t>(lights));
    wr64(c.rsp + 56, incoming);
    wr8(c.rsp + 64, effects);
    __real_F_140102e10(&c);
    return c.rax;
}
std::uintptr_t scene(void* u,void* renderer,std::int32_t reset,std::int32_t update,
                     std::uintptr_t lights,
                     std::uintptr_t incoming,std::uint8_t effects) {
    const SceneGpu cb{u,clear_target,target,pipeline,state,texture,constant,
                      fullscreen,range,viewport,count,start,original_scene};
    static thread_local aw::ReadableSceneState history;
    const bool readable = readable_profile();
    const bool compact = readable && aw::readable_scene_supported(renderer, bridge(u).geometry());
    aw_renderer_handheld_room(compact);
    // The intro's automatic probe may still write its temporary effect level.
    const int quality = aw_graphics_quality();
    if (quality >= 0) effects = static_cast<std::uint8_t>(quality);
    return aw::render_readable_scene(cb, history, renderer,
        static_cast<std::uint32_t>(reset), static_cast<std::uint32_t>(update),
        reinterpret_cast<const SceneLightRange*>(lights), incoming, effects, compact, bridge(u).geometry());
}
std::uintptr_t credits(void* user, void* renderer) {
    auto& c = bridge(user).arguments(reinterpret_cast<std::uintptr_t>(renderer));
    F_140102cc0(&c);
    return c.rax;
}
void* begin_geometry(void* u) {
    auto& b=bridge(u); b.arguments(); return reinterpret_cast<void*>(b.call(0x218));
}
void pack(void* u,void* output) {
    auto& b=bridge(u);
    const auto renderer=reinterpret_cast<const void*>(b.caller.rcx);
    const bool compact=readable_profile() && !(rd8(b.caller.rcx+0x19d9d4)&2) &&
        aw::readable_scene_supported(renderer,b.geometry());
    constexpr std::uint64_t unused=(UINT64_C(1)<<4)|(UINT64_C(1)<<5)|(UINT64_C(1)<<6)|
        (UINT64_C(1)<<37)|(UINT64_C(1)<<38)|(UINT64_C(1)<<39);
    b.packed=aw_pack_geometry_selected(b.geometry(),output,32,compact?~unused:UINT64_MAX);
}
void end_geometry(void* u) {
    auto& b=bridge(u); auto& c=b.arguments(); c.rax=b.packed;
    // The existing GLES prefix-upload path recognizes this verified seam.
    wr64(c.rsp,0x140104875ull); b.call(0x220);
}
void upload(void* u,std::uintptr_t h,const void* data,std::uint32_t size) {
    auto& b=bridge(u); b.arguments(h,reinterpret_cast<std::uintptr_t>(data),size); b.call(0x1f0);
}
void upload_texture(void* u,std::uintptr_t h,const void* data,std::uint32_t w,std::uint32_t hgt) {
    auto& b=bridge(u); b.arguments(h,reinterpret_cast<std::uintptr_t>(data),w,hgt); b.call(0x1e0);
}
void presentation(void* u,std::int32_t* position,std::int32_t* size) {
    PresentationSize drawable,origin,extent;
    std::memcpy(&drawable,reinterpret_cast<const std::byte*>(bridge(u).geometry())+0x89ffa8,8);
    presentation_viewport(drawable,origin,extent);
    std::memcpy(position,&origin,8); std::memcpy(size,&extent,8);
}
void drawable(void* u,std::int32_t* size) {
    std::memcpy(size,reinterpret_cast<const std::byte*>(bridge(u).geometry())+0x89ffa8,8);
}
void backbuffer(void* u) { auto& b=bridge(u); b.arguments(); b.call(0x1b8); }
void clear_backbuffer(void* u) { auto& b=bridge(u); b.arguments(); b.call(0x1a8); }
} // namespace

extern "C" void F_140104830(CPU* c) {
    static bool pending_reset = false;
    if (!aw_renderer_draw_frame()) {
        pending_reset = pending_reset || static_cast<std::uint8_t>(c->r8) != 0;
        // Scene rendering normally drains these per-tick light queues.
        wr32(c->rcx+0x19d7a8,0);
        wr32(c->rcx+0x19d8ac,0);
        c->rsp+=8;
        return;
    }
    const auto current_scene = rd64(0x142d285f8ull);
    aw_renderer_intro_scene(current_scene && rd32(current_scene + 0x754cc) == 1);
    Bridge b(*c);
    const bool compact = readable_profile() && aw::readable_scene_supported(
        reinterpret_cast<const void*>(c->rcx), b.geometry());
    aw_renderer_handheld_room(compact);
    if (!compact) aw_renderer_compact_active(0);
    const animalwell::FrameCallbacks cb{&b,begin_geometry,pack,end_geometry,upload,constant,
        viewport,scene,credits,pipeline,state,texture,fullscreen,
        count,signed_start,signed_range,upload_texture,presentation,drawable,backbuffer,clear_backbuffer};
    animalwell::FrameInputs in{static_cast<std::int32_t>(c->r8),static_cast<std::int32_t>(c->r9),
        rd8(c->rsp+40),rd8(c->rsp+48),rd64(c->rsp+56),rd64(c->rsp+64),rd8(c->rsp+72)};
    if (pending_reset) in.scene_mode |= 1;
    pending_reset = false;
    animalwell::render_frame(cb,reinterpret_cast<void*>(c->rcx),in);
    c->rsp+=8;
}
extern "C" void __wrap_F_140102e10(CPU* c) {
    Bridge b(*c);
    c->rax = scene(&b, reinterpret_cast<void*>(c->rcx), static_cast<std::int32_t>(c->rdx),
                   static_cast<std::int32_t>(c->r8), rd64(c->rsp + 48), rd64(c->rsp + 56),
                   rd8(c->rsp + 64));
    c->rsp += 8;
}
extern "C" void F_140052100(CPU* c) {
    auto& geometry=*reinterpret_cast<AwGeometryState*>(rd64(0x142be1e20ull));
    const auto* scene=reinterpret_cast<const void*>(rd64(0x142d285f8ull));
    animalwell::render_light_geometry(geometry,scene,
        *reinterpret_cast<const animalwell::QueuedLight*>(c->rcx));
    c->rsp+=8;
}
extern "C" void F_14006bd70(CPU* c) {
    const auto& geometry=*reinterpret_cast<const AwGeometryState*>(rd64(0x142be1e20ull));
    auto* scene=reinterpret_cast<std::byte*>(rd64(0x142d285f8ull));
    auto& queues=*reinterpret_cast<animalwell::LightQueues*>(scene+0x3e58c8);
    animalwell::queue_light(queues,std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(c->rcx)),
        std::bit_cast<std::int32_t>(static_cast<std::uint32_t>(c->rcx>>32)),
        static_cast<std::uint32_t>(c->rdx),static_cast<std::int32_t>(c->r8),
        static_cast<std::uint8_t>(c->r9),aw_render_offset_get(&geometry));
    c->rsp+=8;
}
