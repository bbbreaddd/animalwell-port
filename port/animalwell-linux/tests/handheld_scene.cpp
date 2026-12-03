#include "readable_scene.hpp"
#include "animalwell/geometry_queries.h"
#include "game_renderer.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <vector>

namespace {
int compact_active = -1;
constexpr std::uintptr_t handle_base = 0x100000;

void require(bool okay, const char* reason) {
    if (!okay) throw std::runtime_error(reason);
}
template<class T> void put(void* data, std::size_t offset, T value) {
    std::memcpy(static_cast<std::byte*>(data) + offset, &value, sizeof value);
}
template<class T> T get(const void* data, std::size_t offset) {
    T value;
    std::memcpy(&value, static_cast<const std::byte*>(data) + offset, sizeof value);
    return value;
}

struct Draw {
    unsigned pipeline;
    int bin; // -1 denotes a fullscreen draw.
};
struct OriginalSceneCall {
    std::uint32_t effects, reset;
    std::uint8_t update;
};
struct Context {
    std::array<std::int32_t, 53> counts{};
    std::map<unsigned, unsigned> drawn_bins;
    std::vector<Draw> draws;
    std::vector<std::uintptr_t> target_phases;
    std::map<std::uintptr_t, unsigned> cleared;
    std::vector<OriginalSceneCall> original_scene_calls;
    std::array<std::uintptr_t, 10> textures{};
    std::uintptr_t target = 0;
    unsigned pipeline = 0;
    int expected_active = 1;
    unsigned lit_player_draws = 0;
};
Context& context(void* user) { return *static_cast<Context*>(user); }
void clear(void* user, std::uintptr_t target) { ++context(user).cleared[target]; }
void target(void* user, std::uintptr_t value) {
    auto& c = context(user);
    c.target = value;
    if (c.target_phases.empty() || c.target_phases.back() != value)
        c.target_phases.push_back(value);
}
void pipeline(void* user, std::uintptr_t value) {
    auto& c = context(user);
    require(compact_active == c.expected_active ||
                (c.expected_active && value == handle_base + 0xbe8 + 8),
            "Material selection changed after graph drawing began");
    c.pipeline = unsigned(value - handle_base - 8);
}
void state(void*, std::uint32_t) {}
void texture(void* user, std::uint32_t slot, std::uintptr_t value, std::uint32_t) {
    context(user).textures.at(slot) = value;
}
void constant(void*, std::uint32_t, std::uintptr_t) {}
void check_samplers(Context& c) {
    std::vector<unsigned> slots;
    switch (c.pipeline) {
    case 0xc08:
        slots = {0, 1, 2, 5};
        require(c.textures[1] == handle_base + 0x6a0 &&
                    c.textures[2] == handle_base + 0x6d0 &&
                    c.textures[5] == handle_base + 0x6e0,
                "Background material lost authored light or layer coverage");
        break;
    case 0xbe8: case 0xbc8:
        slots = {0, 1, 4, 7};
        require(c.textures[1] == handle_base + 0x6a0,
                "Sprite material lost the combined authored and queued light image");
        break;
    case 0xce8: slots = {0, 4, 7, 9}; break;
    case 0xb48: slots = {0, 2, 3}; break;
    case 0xb88: case 0xd28: slots = {2}; break;
    case 0xae8: slots = {4}; break;
    case 0xee8: return; // Compact585 has no framebuffer sampler.
    case 0xb08: slots = {0, 2}; break;
    case 0xb28: slots = {0, 1, 3}; break;
    case 0xa48: slots = {0, 1}; break;
    default: slots = {0}; break;
    }
    for (unsigned slot : slots) {
        require(c.textures[slot] != 0, "An active sampler has no defined input");
        require(c.textures[slot] != c.target, "Graph samples its own draw target");
    }
    if (c.pipeline == 0xc08) {
        for (unsigned offset : {0x690, 0x6d0, 0x6e0})
            require(c.cleared.contains(handle_base + offset),
                    "Material sampled a layer before it was initialized");
    }
}
void fullscreen(void* user) {
    auto& c = context(user);
    if (compact_active) check_samplers(c);
    c.draws.push_back({c.pipeline, -1});
}
void range(void* user, std::uint32_t first, std::uint32_t size) {
    auto& c = context(user);
    if (compact_active) check_samplers(c);
    require(size == 3, "Synthetic bin range changed length");
    const unsigned bin = first / 1000;
    if (c.expected_active && !compact_active) {
        require(bin == 14 && c.pipeline == 0xbe8 &&
                    c.textures[1] == handle_base + 0x6a0,
                "Original lighting must be limited to the player draw");
        ++c.lit_player_draws;
    }
    ++c.drawn_bins[bin];
    c.draws.push_back({c.pipeline, int(bin)});
}
void viewport(void*, float, float, float, float) {}
std::int32_t count(void* user, std::uint32_t bin) { return context(user).counts.at(bin); }
std::uint32_t start(void*, std::uint32_t bin) { return bin * 1000; }
std::uintptr_t original_scene(void* user, void*, std::uint32_t reset, std::uint32_t update,
                              const animalwell::SceneLightRange*, std::uintptr_t,
                              std::uint8_t effects) {
    auto& c = context(user);
    c.original_scene_calls.push_back({effects, reset, static_cast<std::uint8_t>(update)});
    return handle_base + 0x6f0;
}
std::size_t draw_position(const Context& c, unsigned pipeline, int bin = -1) {
    for (std::size_t i = 0; i < c.draws.size(); ++i)
        if (c.draws[i].pipeline == pipeline && c.draws[i].bin == bin) return i;
    throw std::runtime_error("Required graph draw is missing");
}
void all_bins(Context& c) {
    c = Context{};
    c.counts.fill(3);
    c.counts[52] = 0;
}
}

// The graph test stubs only material selection; no SDL/GLES context is needed.
extern "C" void aw_renderer_compact_active(int value) { compact_active = value; }

int main() {
    try {
        std::vector<std::byte> renderer(0x1a0000);
        auto geometry = std::make_unique<AwGeometryState>();
        // Encode layout offsets into otherwise opaque, fake resource handles.
        for (unsigned offset = 0x600; offset <= 0xf98; offset += 8)
            put(renderer.data(), offset, handle_base + offset);
        put(renderer.data(), 0x578, std::uint32_t{1});
        put(renderer.data(), 0x588, 180.0f);
        Context c;
        all_bins(c);
        const animalwell::SceneGpu gpu{&c, clear, target, pipeline, state, texture,
            constant, fullscreen, range, viewport, count,
            start, original_scene};
        aw::ReadableSceneState history;
        auto render = [&](std::uint32_t reset, std::uint32_t update, std::uint8_t effects,
                          std::uintptr_t incoming = 0, bool handheld = true,
                          const animalwell::SceneLightRange* lights = nullptr) {
            return aw::render_readable_scene(gpu, history, renderer.data(), reset,
                                            update, lights, incoming, effects, handheld);
        };
        setenv("AW_COMPACT_SHADER_DIR", "mock-materials", 1);
        require(aw::readable_scene_supported(renderer.data(), geometry.get()),
                "Supported first-room material state was rejected");
        require(!aw::readable_scene_supported(nullptr, geometry.get()) &&
                    !aw::readable_scene_supported(renderer.data(), nullptr),
                "Missing contexts were accepted for CPU light omission");
        put(renderer.data(), 0x19d7a8, std::uint32_t{11});
        put(renderer.data(), 0x19d8ac, std::uint32_t{1});
        auto result = render(0, 0, 1, 0x777);
        require(result == c.target, "Returned scene differs from final bound target");
        for (unsigned bin : {0, 1, 2, 3, 7, 8, 10, 13, 15, 16, 18, 21, 22, 23, 24,
                             25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 36, 40, 49, 50, 51})
            require(c.drawn_bins[bin] == 1, "Visible single-use bin missing or duplicated");
        for (unsigned bin : {9, 11, 12, 14, 17, 19, 20})
            require(c.drawn_bins[bin] == 2, "Raw coverage or material sprite bin missing");
        for (unsigned bin : {4, 5, 6, 35, 37, 38, 39, 41, 42, 43, 44,
                             45, 46, 47, 48, 52})
            require(c.drawn_bins[bin] == 0, "Removed effect or frame-owned UI bin drawn");
        require(draw_position(c, 0xc08) < draw_position(c, 0xd68, 7) &&
                    draw_position(c, 0xd68, 7) < draw_position(c, 0xc08, 8) &&
                    draw_position(c, 0xc08, 8) < draw_position(c, 0xec8),
                "Background7/8 placement changed relative to material passes");
        require(draw_position(c, 0xe48, 24) < draw_position(c, 0xd48, 23) &&
                    draw_position(c, 0xd48, 23) < draw_position(c, 0xd48, 26) &&
                    draw_position(c, 0xd48, 26) < draw_position(c, 0xf68, 40),
                "Foreground layer ordering changed");
        require(draw_position(c, 0xf88) < draw_position(c, 0xc28) &&
                    draw_position(c, 0xc28) < draw_position(c, 0xc48) &&
                    draw_position(c, 0xc48) < draw_position(c, 0xc08),
                "Visibility packing and blur must precede lighting");
        require(draw_position(c, 0xe28, 22) < draw_position(c, 0xc08),
                "Background material must consume authored emission before drawing");
        require(c.cleared[handle_base + 0x6a0] == 1,
                "Authored light mask must clear reused visibility scratch only once");
        for (unsigned removed : {0xd08, 0xd28, 0xea8, 0xf28, 0xf48})
            require(std::none_of(c.draws.begin(), c.draws.end(), [&](const Draw& draw) {
                        return draw.bin == -1 && draw.pipeline == removed;
                    }), "Removed lighting or blur fullscreen pass remains");
        require(!get<std::uint32_t>(renderer.data(), 0x19d7a8) &&
                    !get<std::uint32_t>(renderer.data(), 0x19d8ac),
                "Omitted lighting counters were not consumed");

        all_bins(c);
        c.counts[49] = c.counts[50] = c.counts[33] = 0;
        render(0, 0, 1);
        require(c.target_phases.size() == 18, "Base graph target phase budget changed");

        all_bins(c);
        put(renderer.data(), 0x19d9d4, std::uint8_t{24});
        render(0, 0, 0);
        require(draw_position(c, 0xf48) < draw_position(c, 0xec8) &&
                    draw_position(c, 0xf28) < draw_position(c, 0xec8),
                "Authored procedural scenery must survive reduced effects quality");
        put(renderer.data(), 0x19d9d4, std::uint8_t{0});

        all_bins(c);
        c.counts[52] = 3;
        render(0, 0, 1);
        require(c.drawn_bins[52] == 1 &&
                    draw_position(c, 0xce8) < draw_position(c, 0xc08) &&
                    draw_position(c, 0xb88) < draw_position(c, 0xb48) &&
                    draw_position(c, 0xb48) < draw_position(c, 0xb28, 32),
                "Backdrop or model composition is missing or out of order");

        require(std::count_if(c.draws.begin(), c.draws.end(), [](const Draw& draw) {
                    return draw.bin == -1 && draw.pipeline == 0xb48;
                }) == 1, "UV composition must draw once on the cleared target");

        std::array<animalwell::SceneLightRange, 16> lights;
        lights.fill({0, 3});
        for (const int requested : {0, 1, 16, 17, -1}) {
            all_bins(c);
            put(renderer.data(), 0x19d7a8, std::int32_t(requested));
            put(renderer.data(), 0x19d8ac, std::int32_t{0});
            render(0, 1, 0, 0, true, lights.data());
            const unsigned emitted = unsigned(std::clamp(requested, 0, 16));
            const auto gathers = std::count_if(c.draws.begin(), c.draws.end(), [](const Draw& draw) {
                return draw.bin == -1 && draw.pipeline == 0xf08;
            });
            require(c.drawn_bins[35] == emitted && gathers == (emitted ? 1 : 0),
                    "Light gathering must follow the emitted atlas range count");
            require(c.cleared[handle_base + 0x6a0] == 1 && c.drawn_bins[22] == 1,
                    "Empty lights must retain the opaque-black clear and emissive fixtures");
            if (emitted)
                require(draw_position(c, 0xdc8, 35) < draw_position(c, 0xf08) &&
                            draw_position(c, 0xc08, 8) < draw_position(c, 0xf08) &&
                            draw_position(c, 0xf08) < draw_position(c, 0xb88),
                        "Queued lights must gather after background rendering");
        }

        // Exercise ordering across optional reflection, distortion, mosaic and
        // inversion. Moving visibility directly into final grading would fail.
        all_bins(c);
        put(renderer.data(), 0x588, 120.0f);
        put(renderer.data(), 0x574, 0.25f);
        put(renderer.data(), 0x578, std::uint32_t{2});
        result = render(0, 0, 1);
        const std::array<std::size_t, 10> ordered{
            draw_position(c, 0xb88), draw_position(c, 0xae8),
            draw_position(c, 0xee8, 28), draw_position(c, 0xd48, 29),
            draw_position(c, 0xac8), draw_position(c, 0xd48, 31),
            draw_position(c, 0xa88), draw_position(c, 0xaa8),
            draw_position(c, 0xa68), draw_position(c, 0xa48)};
        require(std::adjacent_find(ordered.begin(), ordered.end(),
                    [](auto a, auto b) { return a >= b; }) == ordered.end(),
                "Visibility, overlay, reflection or final grading order changed");
        require(result == c.target, "Post-processing returned the wrong ping-pong target");

        const std::array<unsigned, 7> fluid_targets{0x708, 0x710, 0x718, 0x720, 0x750, 0x758, 0x748};
        auto check_fallback = [&](std::uint32_t reset, std::uint32_t update,
                                  std::uint8_t effects, bool clear_targets,
                                  bool pending_after, bool handheld = true) {
            const bool forced_reset = history.fluid_reset_pending;
            require(render(reset, update, effects, 0, handheld) == handle_base + 0x6f0,
                    "Fallback returned the wrong scene target");
            require(compact_active == c.expected_active, "Special scene used the wrong lighting policy");
            require(c.original_scene_calls.size() == 1, "Fallback omitted the translated scene callback");
            const auto& call = c.original_scene_calls.front();
            require(call.effects == effects &&
                        call.reset == (forced_reset ? 1u : reset) &&
                        call.update == static_cast<std::uint8_t>(update),
                    "Fallback changed quality, reset or update arguments");
            for (unsigned offset : fluid_targets)
                require(c.cleared[handle_base + offset] == (clear_targets ? 1u : 0u),
                        "Compact transition did not clear each fluid target exactly once");
            require(!history.compact_last_scene && history.fluid_reset_pending == pending_after,
                    "Fallback lost renderer-local reset history");
        };
        for (unsigned scenario = 0; scenario < 11; ++scenario) {
            all_bins(c);
            c.expected_active = scenario < 2 ? 0 : 1;
            history = {true, true};
            geometry->counts[52] = 0;
            put(renderer.data(), 0x19d9d4, std::uint8_t{0});
            for (unsigned offset : {0x2d0, 0x2d4, 0x2d8})
                put(renderer.data(), offset, std::uint32_t{0});
            setenv("AW_COMPACT_SHADER_DIR", "mock-materials", 1);
            if (scenario == 0) unsetenv("AW_COMPACT_SHADER_DIR");
            if (scenario == 1) setenv("AW_COMPACT_SHADER_DIR", "", 1);
            if (scenario == 2) c.counts[52] = geometry->counts[52] = 3;
            if (scenario >= 3 && scenario <= 7)
                put(renderer.data(), 0x19d9d4, std::uint8_t(2u << (scenario - 3)));
            if (scenario >= 8) put(renderer.data(), 0x2d0 + (scenario - 8) * 4, std::uint32_t{1});
            const bool compact = scenario >= 2;
            require(aw::readable_scene_supported(renderer.data(), geometry.get()) == compact,
                    "Room properties changed renderer selection");
            if (compact) {
                render(0, 1, 2);
                require(c.original_scene_calls.empty(), "Compact scene called the translated scene");
                require(c.lit_player_draws == 1 &&
                            !c.cleared.contains(handle_base + 0x6f8) &&
                            !c.cleared.contains(handle_base + 0x700),
                        "Compact scenes must use the lit player and omit bloom");
                const auto cloud_passes = std::count_if(c.draws.begin(), c.draws.end(),
                    [](const Draw& draw) { return draw.bin == -1 && draw.pipeline == 0xd28; });
                require(cloud_passes == (scenario == 4 ? 1 : 0),
                        "Cloud pass did not follow the room's cloud flag");
            } else {
                check_fallback(0, 1, std::uint8_t(scenario % 3), true, false);
            }
        }

        // Empty overlays are neutral only in the shader's finite-coordinate
        // domain; a live overlay and the separate ghost overlay must remain.
        struct OverlayCase { float amplitude, frequency, time; bool omit; };
        constexpr float largest = std::numeric_limits<float>::max();
        constexpr float infinity = std::numeric_limits<float>::infinity();
        constexpr float nan = std::numeric_limits<float>::quiet_NaN();
        const OverlayCase overlay_cases[]{
            {0.05f, 100.0f, 17.0f, true},
            {std::numeric_limits<float>::min(), 0, 0, true},
            {largest / 2, 0, 0, true},
            {0.05f, largest / 2, largest / 2, true},
            {0, 100, 17, false}, {-0.05f, 100, 17, false},
            {std::numeric_limits<float>::denorm_min(), 100, 17, false},
            {largest, 100, 17, false}, {infinity, 100, 17, false},
            {nan, 100, 17, false}, {0.05f, nan, 17, false},
            {0.05f, 100, nan, false}, {0.05f, infinity, 17, false},
            {0.05f, 100, infinity, false},
            {0.05f, largest, largest, false},
        };
        setenv("AW_COMPACT_SHADER_DIR", "mock-materials", 1);
        for (const auto& test : overlay_cases) {
            all_bins(c); c.counts[29] = 0; c.counts[33] = 0;
            put(renderer.data(), 0x5c0, test.amplitude);
            put(renderer.data(), 0x5c4, test.frequency);
            put(renderer.data(), 0x570, test.time);
            render(0, 1, 0);
            const auto draws = std::count_if(c.draws.begin(), c.draws.end(), [](const Draw& d) {
                return d.bin == -1 && d.pipeline == 0xde8;
            });
            require(draws == (test.omit ? 0 : 1), "Empty overlay finite-domain guard is incorrect");
        }
        put(renderer.data(), 0x5c0, 0.05f);
        put(renderer.data(), 0x5c4, 100.0f);
        put(renderer.data(), 0x570, 17.0f);
        for (const auto live_bin : {29u, 33u}) {
            all_bins(c); c.counts[29] = 0; c.counts[33] = 0;
            c.counts[live_bin] = 3;
            render(0, 1, 0);
            const auto draws = std::count_if(c.draws.begin(), c.draws.end(), [](const Draw& d) {
                return d.bin == -1 && d.pipeline == 0xde8;
            });
            require(draws == 1, "Live or ghost overlay composition was removed");
        }

        // A paused canonical scene must have defined textures immediately, while
        // the simulation reset remains pending until a real low-byte update.
        all_bins(c);
        geometry->counts[52] = 0;
        for (unsigned offset : {0x2d0, 0x2d4, 0x2d8}) put(renderer.data(), offset, std::uint32_t{0});
        put(renderer.data(), 0x19d9d4, std::uint8_t{0});
        history = {};
        render(0, 0, 2);
        require(history.compact_last_scene && history.fluid_reset_pending &&
                    c.original_scene_calls.empty(),
                "Compact scene did not defer the complete fluid reset");
        all_bins(c); c.expected_active = 0;
        check_fallback(0, 256, 2, true, true, false);
        all_bins(c); c.expected_active = 0;
        check_fallback(0, 0, 1, false, true, false);
        all_bins(c); c.expected_active = 0;
        check_fallback(0, 1, 2, false, false, false);
        unsetenv("AW_COMPACT_SHADER_DIR");
        all_bins(c); c.expected_active = 0;
        check_fallback(0, 0, 0, false, false);
        all_bins(c); c.expected_active = 0;
        check_fallback(1, 1, 1, false, false);
        history = {}; // Another renderer must not inherit a previous reset.
        all_bins(c); c.expected_active = 0;
        check_fallback(0, 1, 2, false, false);
        std::puts("PASS visible bins7/8 and all layers, no target feedback, lighting drain, eighteen base phases, visibility/reflection/grading order, game-wide compact rendering and paused fluid reset transitions");
    } catch (const std::exception& error) {
        std::fprintf(stderr, "FAIL %s\n", error.what());
        return 1;
    }
}
