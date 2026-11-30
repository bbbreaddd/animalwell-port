#include "animalwell/font_runtime.hpp"
#include "game_platform.hpp"
#include "cpu.h"
#include <cstdlib>

namespace {
void* scene(){return reinterpret_cast<void*>(rd64(0x142d285f8ull));}
AwGeometryState& geometry(){return *reinterpret_cast<AwGeometryState*>(rd64(0x142be1e20ull));}
const void* current(void*){return scene();}
std::uint8_t held(void* user,std::uint16_t mask){
    CPU call=*static_cast<CPU*>(user);call.rcx=mask;
    if(!aw_platform_call(&call,0xa0))std::abort();
    return static_cast<std::uint8_t>(call.rax);
}
}
extern "C" void F_14006e2e0(CPU* c){
    auto* root=scene();animalwell::font_select_control_bank(root,static_cast<std::int32_t>(c->rcx));
    c->rax=reinterpret_cast<std::uintptr_t>(root);c->rsp+=8;
}
extern "C" void F_14006e2f0(CPU* c){
    c->rax=reinterpret_cast<std::uintptr_t>(animalwell::font_current(scene()));c->rsp+=8;
}
extern "C" void F_14006e310(CPU* c){
    auto* root=scene();animalwell::font_select(root,static_cast<std::int32_t>(c->rcx));
    c->rax=reinterpret_cast<std::uintptr_t>(root);c->rsp+=8;
}
extern "C" void F_14006e320(CPU* c){
    const animalwell::FontControlCallbacks cb{c,current,held};
    const auto* root=static_cast<const std::uint8_t*>(scene());const bool hidden=root[0xa84b4]&1;
    c->rax=reinterpret_cast<std::uintptr_t>(root);
    if(!hidden){
        animalwell::font_draw_notice(cb,geometry(),reinterpret_cast<const std::uint16_t*>(c->rcx),reinterpret_cast<const std::uint8_t*>(c->rdx));
        c->rax=reinterpret_cast<std::uintptr_t>(&geometry());
    }
    c->rsp+=8;
}
extern "C" void F_14006e470(CPU* c){
    c->rax=static_cast<std::uint32_t>(animalwell::font_text_width(scene(),reinterpret_cast<const std::uint16_t*>(c->rcx)));c->rsp+=8;
}
extern "C" void F_14006e510(CPU* c){
    const auto* text=reinterpret_cast<const std::uint16_t*>(c->r8);
    if(text){
        animalwell::font_draw_text(geometry(),scene(),static_cast<std::int32_t>(c->rcx),static_cast<std::int32_t>(c->rdx),text);
        c->rax=reinterpret_cast<std::uintptr_t>(&geometry());
    }
    c->rsp+=8;
}
extern "C" void F_14006e650(CPU* c){
    const animalwell::FontControlCallbacks cb{c,current,held};
    animalwell::font_draw_control(cb,geometry(),static_cast<std::int32_t>(c->rcx),static_cast<std::int32_t>(c->rdx),static_cast<std::uint32_t>(c->r8));
    c->rax=reinterpret_cast<std::uintptr_t>(&geometry());c->rsp+=8;
}
extern "C" void F_1400ff580(CPU* c){
    c->rax=animalwell::font_control_code(static_cast<std::uint32_t>(c->rcx),static_cast<std::uint8_t>(c->rdx));c->rsp+=8;
}
