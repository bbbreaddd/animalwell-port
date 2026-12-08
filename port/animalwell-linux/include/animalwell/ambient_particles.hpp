#pragma once
#include "animalwell/geometry_queries.h"
#include "animalwell/random_source.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
namespace animalwell {
struct AmbientParticle {
    float x,y,unused,velocity_y,width,height,brightness,phase;
    std::uint32_t age;
};
struct GlowParticlePool {
    std::int32_t spawn_tick,cursor;
    std::uint8_t initialized;
    std::array<std::byte,3> reserved;
    std::array<AmbientParticle,68> particles;
};
struct AtlasParticlePool {
    std::int32_t spawn_tick,cursor;
    std::array<std::uint32_t,2> reserved;
    std::array<AmbientParticle,60> particles;
};
static_assert(sizeof(AmbientParticle)==36);
static_assert(offsetof(GlowParticlePool,particles)==12);
static_assert(offsetof(AtlasParticlePool,particles)==16);
struct AmbientParticleServices {
    RandomSource random;
    void* user;
    float (*sine)(void*,float);
};
// Original 0x14002cb90 and0x1400734e0. Pools are disjoint from live geometry,
// scene and atlas backing. Scalar services preserve those inputs and roots;
// random.next consumes one CRT sample in0..32767. Glow count is at most68;
// nonpositive counts retain the original skipped draw/initialization loops. Cursors
// address their pools. All selected draw helpers retain their usual domains.
// Scene extends through the light queues and background uniform fields.
// Sparse emission draws every fourth particle; updates, RNG and queued lights
// retain the original sequence.
void draw_glow_particles(const AmbientParticleServices&,GlowParticlePool&,
    AwGeometryState&,void* scene,std::uint32_t color,std::int32_t diameter,
    std::int32_t count,bool sparse=false);
void draw_atlas_particles(const AmbientParticleServices&,AtlasParticlePool&,
    AwGeometryState&,void* scene,std::uint32_t color,std::int32_t bin,float scale,bool sparse=false);
}
