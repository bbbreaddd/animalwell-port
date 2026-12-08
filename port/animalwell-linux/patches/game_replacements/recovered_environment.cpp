#include "animalwell/map_pixels.hpp"
#include "animalwell/atlas.h"
#include "animalwell/light_environment.hpp"
#include "handheld_profile.hpp"
#include "cpu.h"

#include <cfenv>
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

extern "C" void __real_F_14001a160(CPU*);
extern "C" void __real_F_1400658f0(CPU*);
extern "C" void __real_F_140065970(CPU*);
namespace {
std::int32_t integer(std::uint64_t n) {return std::bit_cast<std::int32_t>(std::uint32_t(n));}
const AwGeometryState* geometry() {return reinterpret_cast<const AwGeometryState*>(rd64(0x142be1e20ull));}
const animalwell::RoomMap& map(const AwGeometryState* g) {
 return *reinterpret_cast<const animalwell::RoomMap*>(reinterpret_cast<const unsigned char*>(g)+0x2d0+std::ptrdiff_t(animalwell::light_active_world(*g))*sizeof(animalwell::RoomMap));
}
const animalwell::Tile& tile(const AwGeometryState* g,animalwell::RoomCoordinate room,int x,int y,int layer) {
 const auto& missing=*reinterpret_cast<const animalwell::Room*>(0x142098fb4ull);
 return animalwell::room_tile(map(g),missing,room,x,y,layer);
}
bool live(const AwGeometryState* g) {return g && std::uint32_t(animalwell::light_active_world(*g))<5;}
}
extern "C" void __wrap_F_14001a160(CPU* c) {
 if(!aw::readable_profile_active())return __real_F_14001a160(c);
 const auto* g=geometry();const auto layer=integer(c->r9);
 if(!live(g)||!c->rcx||(layer!=0&&layer!=1))return __real_F_14001a160(c);
 const auto room=std::bit_cast<animalwell::RoomCoordinate>(rd16(c->rcx));
 c->rax=reinterpret_cast<std::uintptr_t>(&tile(g,room,integer(c->rdx),integer(c->r8),layer));c->rsp+=8;
}
extern "C" void __wrap_F_1400658f0(CPU* c) {
 if(!aw::readable_profile_active())return __real_F_1400658f0(c);
 const auto* g=geometry();if(!live(g))return __real_F_1400658f0(c);
 const auto x=integer(c->rcx),y=integer(c->rdx);const auto mask=std::uint32_t(c->r8);
 const animalwell::RoomCoordinate room{std::uint8_t(x/40),std::uint8_t(y/22)};
 const auto local_x=std::bit_cast<std::int32_t>(std::uint32_t(x)-std::uint32_t(int(std::bit_cast<std::int8_t>(room.x))*40));
 const auto local_y=std::bit_cast<std::int32_t>(std::uint32_t(y)-std::uint32_t(int(std::bit_cast<std::int8_t>(room.y))*22));
 const auto* atlas=*reinterpret_cast<const AwSpriteAtlasEntry* const*>(reinterpret_cast<const unsigned char*>(g)+0x89d068);
 if(!atlas)return __real_F_1400658f0(c);
 const auto flags=atlas[tile(g,room,local_x,local_y,0).id].flags;
 c->rax=(mask&0xffff0000u)|(mask&flags);c->rsp+=8;
}
extern "C" void __wrap_F_140065970(CPU* c) {
 if(!aw::readable_profile_active())return __real_F_140065970(c);
 const auto* g=geometry();const auto* scene=reinterpret_cast<const std::byte*>(rd64(0x142d285f8ull));
 const auto x=integer(c->rdx);
 if(!live(g)||!scene||!c->rcx||x<0||x>65535)return __real_F_140065970(c);
 const auto room=std::bit_cast<animalwell::RoomCoordinate>(rd16(c->rcx));
 c->rax=animalwell::light_masked_tile_flags({g,scene},room,x,integer(c->r8),std::uint16_t(c->r9));c->rsp+=8;
}

extern "C" void __real_F_14006b820(CPU*);

extern "C" void __wrap_F_14006b820(CPU* cpu) {
    if (!aw::readable_profile_active() || (cpu->mxcsr & 0x6000u) ||
        std::fegetround() != FE_TONEAREST) {
        __real_F_14006b820(cpu);
        return;
    }
    const auto* geometry = reinterpret_cast<const AwGeometryState*>(rd64(0x142be1e20ull));
    auto* scene = reinterpret_cast<void*>(rd64(0x142d285f8ull));
    if (!geometry || !scene) {
        __real_F_14006b820(cpu);
        return;
    }
    animalwell::update_room_map_pixels(scene, *geometry, std::uint16_t(cpu->rcx));
    cpu->rsp += 8;
}
