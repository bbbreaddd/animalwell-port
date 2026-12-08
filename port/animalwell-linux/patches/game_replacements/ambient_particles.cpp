#include "animalwell/ambient_particles.hpp"
#include "animalwell/atlas.h"
#include "animalwell/light_queue.hpp"
#include "animalwell/shadow_geometry.hpp"
#include "animalwell/radial_geometry.hpp"
#include "animalwell/render_state.h"
#include <bit>
#include <cstring>
#include <limits>
namespace animalwell {
namespace {
constexpr float sample_scale = std::bit_cast<float>(std::uint32_t{0x38000100});
float random_scaled(const RandomSource& source, float extent) {
    const float sample = static_cast<float>(source.next(source.user));
    const float scaled_extent = extent * sample_scale;
    return scaled_extent * sample;
}
float random_float_range(const RandomSource& source, float lower, float upper) {
    const float sample = static_cast<float>(source.next(source.user));
    const float difference = upper - lower;
    const float scaled_difference = difference * sample_scale;
    const float offset = sample * scaled_difference;
    return lower + offset;
}

template<class T> T read(const void* p,std::ptrdiff_t n) {
    T value;std::memcpy(&value,static_cast<const std::byte*>(p)+n,sizeof value);return value;
}
template<class T> void write(void* p,std::ptrdiff_t n,T value) {
    std::memcpy(static_cast<std::byte*>(p)+n,&value,sizeof value);
}
std::int32_t increment(std::int32_t value) {
    return std::bit_cast<std::int32_t>(std::uint32_t(value)+1u);
}
std::int32_t coordinate(float value) {
    return value>=-2147483648.0f && value<2147483648.0f
        ?std::int32_t(value):std::numeric_limits<std::int32_t>::min();
}
std::uint32_t tint(std::uint32_t rgb,float alpha) {
    return (std::uint32_t(coordinate(alpha))<<24)|rgb;
}
float time_angle(const void* scene,unsigned index,float phase) {
    const auto ticks=read<std::uint32_t>(scene,0x9360c)+index;
    return float(std::bit_cast<std::int32_t>(ticks))*0.005f+phase;
}
void seed_glow(const AmbientParticleServices& c,AmbientParticle& p) {
    p.age=0;p.brightness=0;
    p.x=random_float_range(c.random,0,320);
    p.y=random_float_range(c.random,0,196);
    p.velocity_y=random_float_range(c.random,0.2f,-0.2f);
    const auto size=random_float_range(c.random,4,8);
    p.width=size;p.height=size;
    p.phase=random_scaled(c.random,std::bit_cast<float>(0x40c90fdbu));
}
}
void draw_glow_particles(const AmbientParticleServices& c,GlowParticlePool& pool,
    AwGeometryState& geometry,void* scene,std::uint32_t color,
    std::int32_t diameter,std::int32_t count,bool sparse) {
    if (!pool.initialized) {
        for (std::int32_t i=0;i<count;++i) {
            const auto cursor=pool.cursor;
            pool.cursor=increment(cursor)%count;
            seed_glow(c,pool.particles[cursor]);
            pool.spawn_tick=0;
        }
        pool.initialized=1;
    }
    aw_render_attribute_push_copy(&geometry);
    const auto rgb=color&0xffffff;
    for (std::int32_t i=0;i<count;++i) {
        auto& p=pool.particles[i];
        auto age=p.age;
        if (age>=960) continue;
        if (!read<std::uint8_t>(scene,0x93608)) {
            const auto drift=c.sine(c.user,time_angle(scene,unsigned(i),p.phase));
            p.x=drift*0.25f+p.x;
            p.y=p.y+p.velocity_y;
            p.age=++age;
        }
        const auto wave=c.sine(c.user,float(age)*std::bit_cast<float>(0x3b567751u));
        p.brightness=wave*0.4f;
        p.width=wave*1.6f;p.height=wave*1.6f;
        aw_render_attribute_set(&geometry,std::bit_cast<std::int32_t>(tint(rgb,wave*204)));
        const auto x=p.width*-0.5f+p.x;
        const auto y=p.y-p.height;
        aw_render_bin_set(&geometry,7);
        if (!sparse || (i & 3)==0) emit_rectangle(geometry,{coordinate(x),coordinate(y)},{1,1});
        aw_render_bin_set(&geometry,22);
        aw_render_attribute_set(&geometry,std::bit_cast<std::int32_t>(tint(rgb,p.brightness*float(color>>24))));
        if (i<16) {
            auto& queues=*reinterpret_cast<LightQueues*>(static_cast<std::byte*>(scene)+0x3e58c8);
            queue_light(queues,coordinate(p.x),coordinate(p.y),tint(rgb,p.brightness),1,0,aw_render_offset_get(&geometry));
        } else if (!sparse || (i & 3)==0) {
            emit_radial_geometry(&geometry,coordinate(p.x),coordinate(p.y),diameter/2,diameter/2);
        }
    }
    if (!read<std::uint8_t>(scene,0x93608)) {
        if (pool.spawn_tick>=15) {
            const auto cursor=pool.cursor;
            pool.cursor=increment(cursor)%68;
            seed_glow(c,pool.particles[cursor]);
            pool.spawn_tick=0;
        }
        pool.spawn_tick=increment(pool.spawn_tick);
    }
    aw_render_attribute_pop(&geometry);
}
void draw_atlas_particles(const AmbientParticleServices& c,AtlasParticlePool& pool,
    AwGeometryState& geometry,void* scene,std::uint32_t color,std::int32_t bin,float scale,bool sparse) {
    aw_render_bin_push(&geometry,bin);
    write(scene,0x2486e0,std::uint64_t{0x42c800003d4ccccd});
    aw_render_attribute_push_copy(&geometry);
    const auto rgb=color&0xffffff;
    for (unsigned i=0;i<60;++i) {
        auto& p=pool.particles[i];
        const auto age=p.age;
        if (age>=600) continue;
        const auto drift=c.sine(c.user,time_angle(scene,i,p.phase));
        p.x=drift*0.125f+p.x;
        const auto width=p.width;
        p.y=p.y+p.velocity_y;
        const auto brightness=c.sine(c.user,float(age)*std::bit_cast<float>(0x3bab92a7u))*0.5f;
        p.brightness=brightness;
        p.width=width+0.05f;
        p.height=p.height+0.03f;
        p.age=age+1;
        aw_render_attribute_set(&geometry,std::bit_cast<std::int32_t>(tint(rgb,brightness*float(color>>24))));
        const auto* atlas=read<const AwSpriteAtlasEntry*>(&geometry,0x89d068);
        if (!sparse || (i & 3)==0) aw_atlas_draw_scaled(&geometry,atlas,0x24,
            coordinate((p.x-p.width*0.5f)*scale),coordinate((p.y-p.height)*scale),
            coordinate(p.width*scale),coordinate(p.height*scale),0,0,0,0);
    }
    if (pool.spawn_tick>10) {
        const auto cursor=pool.cursor;
        pool.cursor=increment(cursor)%60;
        auto& p=pool.particles[cursor];
        p.age=0;p.brightness=0;
        p.x=random_float_range(c.random,0,320);
        p.y=random_float_range(c.random,0,196);
        p.velocity_y=random_float_range(c.random,0.025f,-0.025f);
        p.width=random_float_range(c.random,32,96)*scale;
        p.height=random_float_range(c.random,4,10)*scale;
        p.phase=random_scaled(c.random,std::bit_cast<float>(0x40c90fdbu));
        pool.spawn_tick=0;
    }
    pool.spawn_tick=increment(pool.spawn_tick);
    aw_render_attribute_pop(&geometry);aw_render_bin_pop(&geometry);
}
}
