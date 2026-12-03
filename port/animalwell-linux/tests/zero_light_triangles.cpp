// Keep checks active in Release builds as well.
#ifdef NDEBUG
#undef NDEBUG
#endif
#include "readable_scene.hpp"
#include "animalwell/geometry_queries.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <limits>
#include <memory>
#include <vector>

namespace {
struct Event {
    unsigned type;
    std::array<std::uint64_t, 5> arguments{};
    bool operator==(const Event&) const = default;
};
struct Trace {
    std::vector<Event> events;
    AwGeometryState& geometry;
    int count_delta = 0, start_delta = 0;
    void add(unsigned kind, std::uint64_t a = 0, std::uint64_t b = 0,
             std::uint64_t c = 0, std::uint64_t d = 0, std::uint64_t e = 0) {
        events.push_back({kind, {a,b,c,d,e}});
    }
};
Trace* active;
Trace& trace(void* user) { return *static_cast<Trace*>(user); }
void clear(void* u, std::uintptr_t h) { trace(u).add(1,h); }
void target(void* u, std::uintptr_t h) { trace(u).add(2,h); }
void pipeline(void* u, std::uintptr_t h) { trace(u).add(3,h); }
void state(void* u, std::uint32_t h) { trace(u).add(4,h); }
void texture(void* u, std::uint32_t slot, std::uintptr_t h, std::uint32_t mode) {
    trace(u).add(5,slot,h,mode);
}
void constants(void* u, std::uint32_t slot, std::uintptr_t h) { trace(u).add(6,slot,h); }
void fullscreen(void* u) { trace(u).add(7); }
void range(void* u, std::uint32_t first, std::uint32_t count) { trace(u).add(8,first,count); }
void viewport(void* u, float x, float y, float w, float h) {
    trace(u).add(9,std::bit_cast<std::uint32_t>(x),std::bit_cast<std::uint32_t>(y),
                std::bit_cast<std::uint32_t>(w),std::bit_cast<std::uint32_t>(h));
}
std::int32_t count(void* u, std::uint32_t bin) {
    return trace(u).geometry.counts[bin] + (bin == 34 ? trace(u).count_delta : 0);
}
std::uint32_t start(void* u, std::uint32_t bin) {
    return trace(u).geometry.starts[bin] + (bin == 34 ? trace(u).start_delta : 0);
}
std::uintptr_t original(void* u, void*, std::uint32_t reset, std::uint32_t update,
                        const animalwell::SceneLightRange*, std::uintptr_t incoming,
                        std::uint8_t effects) {
    trace(u).add(10,reset,update,incoming,effects);
    return 0xbeef;
}
template<class T> void store(void* where, std::size_t at, T value) {
    std::memcpy(static_cast<std::byte*>(where) + at, &value, sizeof value);
}
struct Fixture {
    std::unique_ptr<AwGeometryState> geometry = std::make_unique<AwGeometryState>();
    std::vector<AwVertexBlock> blocks;
    int count_delta = 0, start_delta = 0;
    std::vector<std::byte> renderer = std::vector<std::byte>(0x19d9e0);
    Fixture() {
        for (unsigned bin = 0; bin < 53; ++bin) {
            geometry->counts[bin] = 3;
            geometry->starts[bin] = bin * 10000;
        }
        geometry->counts[34] = 4608;
        blocks.resize(22); // 64 complete fans, three 72-vertex fans per full block.
        unsigned remaining = 4608;
        for (std::size_t i = 0; i < blocks.size(); ++i) {
            auto& b = blocks[i];
            const unsigned vertices = std::min(remaining, 216u);
            b.used_bytes = vertices * 32;
            b.next = i + 1 < blocks.size() ? &blocks[i+1] : nullptr;
            for (unsigned v = 0; v < vertices; ++v) {
                store(b.vertices,v*32, (v % 2 ? 2.0e9f : -2147483648.0f));
                store(b.vertices,v*32+4, (v % 3 ? 2.0e9f : -2147483648.0f));
                store(b.vertices,v*32+8, 0.0f);
                store(b.vertices,v*32+12, 0.0f);
                store(b.vertices,v*32+16, std::uint32_t(0));
                std::memset(b.vertices+v*32+20, 0xa5, 12);
            }
            remaining -= vertices;
        }
        geometry->heads[34] = blocks.data();
        geometry->tails[34] = &blocks.back();
        for (std::size_t offset = 0x600; offset <= 0x788; offset += 8)
            store(renderer.data(), offset, std::uintptr_t(offset));
        for (std::size_t offset = 0xa48; offset <= 0xf88; offset += 0x20) {
            store(renderer.data(), offset, std::uint32_t(0));
            store(renderer.data(), offset+8, std::uintptr_t(offset+8));
        }
        store(renderer.data(), 0x588, 200.0f);
        store(renderer.data(), 0x578, std::uint32_t(1));
        store(renderer.data(), 0x19d9d4, std::uint8_t(4|8|16));
    }
    std::vector<Event> run(bool inspect = true, bool handheld = true) {
        Trace result{{},*geometry,count_delta,start_delta};
        active = &result;
        animalwell::SceneGpu gpu{&result,clear,target,pipeline,state,texture,constants,
                                fullscreen,range,viewport,count,start,original};
        aw::ReadableSceneState history;
        animalwell::SceneLightRange lights{0,3};
        store(renderer.data(),0x19d7a8,std::int32_t(1));
        auto scene = aw::render_readable_scene(gpu,history,renderer.data(),1,1,&lights,0x123,2,
                                               handheld,inspect ? geometry.get() : nullptr);
        result.add(12,scene);
        active = nullptr;
        return result.events;
    }
    unsigned char* vertex(unsigned index) {
        for (auto& block : blocks) {
            const auto n = static_cast<unsigned>(block.used_bytes / 32);
            if (index < n) return block.vertices + index * 32;
            index -= n;
        }
        std::abort();
    }
    unsigned char* last_vertex() {
        return blocks.back().vertices + blocks.back().used_bytes - 32;
    }
};
void unchanged(Fixture& fixture) { assert(fixture.run() == fixture.run(false)); }
void retained(Fixture& fixture, const std::vector<std::array<std::uint32_t,2>>& ranges) {
    auto expected = fixture.run(false);
    const Event original_draw{8,{fixture.geometry->starts[34],fixture.geometry->counts[34],0,0,0}};
    const auto it = std::find(expected.begin(),expected.end(),original_draw);
    assert(it != expected.end());
    const auto index = it - expected.begin();
    expected.erase(it);
    std::vector<Event> retained_draws;
    for (const auto& range : ranges)
        retained_draws.push_back({8,{fixture.geometry->starts[34]+range[0],range[1],0,0,0}});
    expected.insert(expected.begin()+index,retained_draws.begin(),retained_draws.end());
    assert(fixture.run() == expected);
}
}
extern "C" void aw_renderer_compact_active(int enabled) { active->add(11,enabled); }

int main() {
    setenv("AW_COMPACT_SHADER_DIR","test-only",1);
    Fixture fixture;
    const auto before_counts = std::vector<std::uint32_t>(fixture.geometry->counts,
                                                         fixture.geometry->counts+53);
    const auto before_starts = std::vector<std::uint32_t>(fixture.geometry->starts,
                                                         fixture.geometry->starts+53);
    auto baseline = fixture.run(false);
    const Event omitted{8,{340000,4608,0,0,0}};
    assert(std::count(baseline.begin(),baseline.end(),omitted) == 1);
    auto expected = baseline;
    expected.erase(std::find(expected.begin(),expected.end(),omitted));
    assert(fixture.run() == expected);
    assert(std::equal(before_counts.begin(),before_counts.end(),fixture.geometry->counts));
    assert(std::equal(before_starts.begin(),before_starts.end(),fixture.geometry->starts));
    // All other geometry, clear/target changes, and foreground composition survive.
    assert(std::count(expected.begin(),expected.end(),Event{8,{220000,3,0,0,0}}) == 1);
    assert(std::count(expected.begin(),expected.end(),Event{3,{0xcf0,0,0,0,0}}) == 1);
    assert(std::count(expected.begin(),expected.end(),Event{1,{0x680,0,0,0,0}}) >= 1);
    std::cout << "PASS: 4608 zero-colored vertices remove only their draw, preserve complete graph\n";

    for (unsigned channel = 0; channel < 4; ++channel) {
        fixture.last_vertex()[16+channel] = 1;
        retained(fixture,{{4605,3}});
        fixture.last_vertex()[16+channel] = 0;
    }
    std::cout << "PASS: any nonzero RGBA component, including RGB with zero alpha, preserves its triangle\n";
    for (unsigned component = 0; component < 4; ++component) {
        const float old = std::bit_cast<float>(std::array<unsigned char,4>{
            fixture.last_vertex()[component*4],fixture.last_vertex()[component*4+1],
            fixture.last_vertex()[component*4+2],fixture.last_vertex()[component*4+3]});
        store(fixture.last_vertex(),component*4,std::numeric_limits<float>::quiet_NaN());
        retained(fixture,{{4605,3}});
        store(fixture.last_vertex(),component*4,std::numeric_limits<float>::infinity());
        retained(fixture,{{4605,3}});
        store(fixture.last_vertex(),component*4,old);
    }
    std::cout << "PASS: nonfinite position or UV conservatively preserves its triangle\n";

    for (unsigned v = 72 * 31; v < 72 * 32; ++v) store(fixture.vertex(v),16,0xff123456u);
    retained(fixture,{{72*31,72}});
    for (unsigned v = 72 * 31; v < 72 * 32; ++v) store(fixture.vertex(v),16,0u);
    std::cout << "PASS: one live fan among 63 zero fans retains exactly 72 vertices\n";
    for (unsigned v : {0u,3u,18u,4607u}) store(fixture.vertex(v),16,1u);
    retained(fixture,{{0,6},{18,3},{4605,3}});
    for (unsigned v : {0u,3u,18u,4607u}) store(fixture.vertex(v),16,0u);
    for (unsigned v = 0; v < 4608; ++v) store(fixture.vertex(v),16,0xffffffffu);
    unchanged(fixture);
    for (unsigned v = 0; v < 4608; ++v) store(fixture.vertex(v),16,0u);
    std::cout << "PASS: adjacent retained triangles coalesce; separated ranges keep ordering\n";
    Fixture crossing;
    crossing.blocks.clear(); crossing.blocks.resize(19);
    unsigned remaining = 4608;
    for (unsigned i = 0; i < crossing.blocks.size(); ++i) {
        auto& b = crossing.blocks[i];
        unsigned n = i == 0 ? 1 : std::min(remaining,256u);
        b.used_bytes = n * 32;
        b.next = i+1 < crossing.blocks.size() ? &crossing.blocks[i+1] : nullptr;
        remaining -= n;
    }
    assert(remaining == 0);
    crossing.geometry->heads[34] = crossing.blocks.data();
    crossing.geometry->tails[34] = &crossing.blocks.back();
    store(crossing.vertex(1),16,1u); store(crossing.vertex(3),16,1u);
    retained(crossing,{{0,6}});
    std::cout << "PASS: triangles can cross vertex blocks without splitting primitives\n";

    fixture.count_delta = 3; unchanged(fixture); fixture.count_delta = 0;
    fixture.start_delta = 1; unchanged(fixture); fixture.start_delta = 0;
    const auto old_start = fixture.geometry->starts[34];
    fixture.geometry->starts[34] = UINT32_MAX - 2; unchanged(fixture);
    fixture.geometry->starts[34] = old_start;
    fixture.geometry->counts[34] += 1; unchanged(fixture); fixture.geometry->counts[34] -= 1;
    fixture.geometry->counts[34] += 3; unchanged(fixture); fixture.geometry->counts[34] -= 3;
    fixture.geometry->counts[34] -= 3; unchanged(fixture); fixture.geometry->counts[34] += 3;
    const int old_bytes = fixture.blocks.back().used_bytes;
    for (int invalid : {0,-1,31,8193}) {
        fixture.blocks.back().used_bytes = invalid;
        unchanged(fixture);
    }
    fixture.blocks.back().used_bytes = old_bytes;
    fixture.geometry->heads[34] = nullptr; unchanged(fixture);
    fixture.geometry->heads[34] = fixture.blocks.data();
    fixture.blocks.back().next = fixture.blocks.data(); unchanged(fixture);
    fixture.blocks.back().next = nullptr;
    std::cout << "PASS: inconsistent count/storage and malformed block metadata preserve draw\n";
    assert(fixture.run(true,false) == fixture.run(false,false));
    fixture.geometry->counts[34] = UINT32_MAX; unchanged(fixture);
    fixture.geometry->counts[34] = 0; unchanged(fixture);
    std::cout << "PASS: full renderer fallback and empty bin preserve original behavior\n";
}
