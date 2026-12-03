#include "readable_scene.hpp"
#include "animalwell/geometry_queries.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <utility>

#include "game_renderer.hpp"

namespace {
template<class T> T load(const void* base, std::size_t offset) {
    T result;
    std::memcpy(&result, static_cast<const std::byte*>(base) + offset, sizeof result);
    return result;
}
bool has_compact_materials() {
    const auto* directory = std::getenv("AW_COMPACT_SHADER_DIR");
    return directory && *directory;
}
bool draw_visible_bin34(const animalwell::SceneGpu& gpu, const AwGeometryState* geometry) {
    if (!geometry) return false;
    const auto count = geometry->counts[34];
    const auto first = geometry->starts[34];
    const auto draw_count = gpu.bin_count(gpu.user, 34);
    if (draw_count <= 0 || count % 3 != 0 ||
        count != static_cast<std::uint32_t>(draw_count) ||
        first != gpu.bin_start(gpu.user, 34) || first > UINT32_MAX - count) return false;
    // Validate the whole packed stream before submitting any partial range.
    std::uint32_t checked = 0;
    for (const auto* block = geometry->heads[34]; block; block = block->next) {
        if (block->used_bytes <= 0 || static_cast<std::size_t>(block->used_bytes) > sizeof block->vertices ||
            block->used_bytes % 32 != 0) return false;
        const auto vertices = static_cast<std::uint32_t>(block->used_bytes / 32);
        if (vertices > count - checked) return false;
        checked += vertices;
    }
    if (checked != count) return false;

    const auto* block = geometry->heads[34];
    int at = 0;
    std::uint32_t run_start = 0, run_count = 0;
    for (std::uint32_t triangle = 0; triangle < count; triangle += 3) {
        bool zero = true;
        for (unsigned corner = 0; corner < 3; ++corner) {
            if (at == block->used_bytes) { block = block->next; at = 0; }
            zero = zero && load<std::uint32_t>(block->vertices, at + 16) == 0;
            for (unsigned component = 0; zero && component < 4; ++component)
                zero = std::isfinite(load<float>(block->vertices, at + component * 4));
            at += 32;
        }
        if (!zero) {
            if (run_count == 0) run_start = triangle;
            run_count += 3;
        } else if (run_count != 0) {
            gpu.draw_range(gpu.user, first + run_start, run_count);
            run_count = 0;
        }
    }
    if (run_count != 0) gpu.draw_range(gpu.user, first + run_start, run_count);
    return true;
}
bool finite_overlay_coordinates(const void* renderer) {
    const float amplitude = load<float>(renderer, 0x5c0);
    const float frequency = load<float>(renderer, 0x5c4);
    const float time = load<float>(renderer, 0x570);
    constexpr float largest = std::numeric_limits<float>::max();
    // The fixed quad and main-atlas constants give UVs in [0,1]. Shader580
    // divides by twice the amplitude, clamps those ratios, then adds a sine
    // displacement. Exclude zero/subnormal divisors and arithmetic overflow.
    return std::isnormal(amplitude) && amplitude > 0 && amplitude <= largest / 2 &&
           std::isfinite(frequency) && std::isfinite(time) &&
           std::abs(double(frequency)) + std::abs(double(time)) <= double(largest);
}
bool visibility_filter_enabled() {
    static const bool enabled = [] {
        const char* filter = std::getenv("AW_HANDHELD_VISIBILITY_FILTER");
        return !filter || std::strcmp(filter, "1") == 0;
    }();
    return enabled;
}
}

bool aw::readable_scene_supported(const void* renderer, const AwGeometryState* geometry) {
    return renderer && geometry && has_compact_materials();
}

namespace aw {
std::uintptr_t render_readable_scene(const animalwell::SceneGpu& gpu, ReadableSceneState& history, void* renderer,
        std::uint32_t reset, std::uint32_t update,
        const animalwell::SceneLightRange* lights, std::uintptr_t incoming, std::uint8_t effects, bool handheld,
        const AwGeometryState* geometry) {
    if (!handheld || !has_compact_materials()) {
        aw_renderer_compact_active(0);
        if (history.compact_last_scene) {
            // Paused fallback frames still sample fluid textures before an update.
            for (const auto offset : {0x708, 0x710, 0x718, 0x720, 0x750, 0x758, 0x748})
                gpu.clear_target(gpu.user, load<std::uintptr_t>(renderer, offset));
            history.compact_last_scene = false;
        }
        if (history.fluid_reset_pending) reset = 1;
        const auto result = gpu.render_original(gpu.user, renderer, reset, update,
                                                     lights, incoming, effects);
        if (static_cast<std::uint8_t>(update)) history.fluid_reset_pending = false;
        return result;
    }
    aw_renderer_compact_active(1);
    history.compact_last_scene = true;
    history.fluid_reset_pending = true;
    auto handle = [&](std::size_t offset) { return load<std::uintptr_t>(renderer, offset); };
    auto clear = [&](std::size_t offset) { gpu.clear_target(gpu.user, handle(offset)); };
    auto target = [&](std::size_t offset) { gpu.bind_target(gpu.user, handle(offset)); };
    auto pipeline = [&](std::size_t offset) {
        gpu.bind_pipeline(gpu.user, handle(offset + 8));
        gpu.set_state(gpu.user, load<std::uint32_t>(renderer, offset));
    };
    auto texture = [&](unsigned slot, std::size_t offset) {
        gpu.bind_texture(gpu.user, slot, handle(offset), 0);
    };
    auto atlas = [&] { gpu.bind_texture(gpu.user, 0, handle(0x600), 0); };
    auto constants = [&](unsigned slot, std::size_t offset) {
        gpu.bind_constants(gpu.user, slot, handle(offset));
    };
    auto count = [&](unsigned bin) { return gpu.bin_count(gpu.user, bin); };
    auto bin = [&](unsigned id) {
        const auto n = count(id);
        if (n > 0) gpu.draw_range(gpu.user, gpu.bin_start(gpu.user, id), std::uint32_t(n));
    };
    auto draw = [&] { gpu.draw_fullscreen(gpu.user); };
    auto optional_geometry = [&] {
        if (count(19) > 0 && handle(0x668)) {
            constants(3, 0x670);
            gpu.bind_texture(gpu.user, 0, handle(0x668), 0);
            bin(19);
            constants(3, 0x608);
            atlas();
        }
    };
    constants(3, 0x608);
    constants(1, 0x780);
    gpu.viewport(gpu.user, 0, 0, 320, 180);

    // Preserve raw layer art and alpha for the cheap, palette-aware materials.
    clear(0x688); target(0x688); pipeline(0xe08);
    if (incoming) { gpu.bind_texture(gpu.user, 0, incoming, 0); bin(0); }
    atlas(); bin(1);
    clear(0x690); target(0x690); pipeline(0xd48); bin(2);
    pipeline(0xe48); bin(3);
    clear(0x6e0); target(0x6e0); pipeline(0xd48); bin(9);
    pipeline(0xe48); bin(11);
    pipeline(0xd48); bin(12); bin(14); bin(17); optional_geometry();
    pipeline(0xe48); bin(20);
    clear(0x6d0); target(0x6d0); pipeline(0xe48); bin(24);
    pipeline(0xd48); bin(23); bin(26);
    pipeline(0xf68); bin(40);

    // Keep the authored red visibility field and its canonical blue/dark
    // multiply response. Normal maps, coverage packing and blur passes vanish.
    clear(0x6e8); target(0x6e8); atlas(); pipeline(0xd48); bin(36);
    if (visibility_filter_enabled()) {
        pipeline(0xf88); texture(2, 0x6d0); texture(3, 0x690); texture(5, 0x6e0); draw();
        texture(0, 0x6e8); target(0x6a0); pipeline(0xc28); draw();
        texture(0, 0x6a0); target(0x6e8); pipeline(0xc48); draw();
    }
    clear(0x6c0); target(0x6c0); atlas(); pipeline(0xdc8);
    const auto queued_lights = static_cast<std::int64_t>(load<std::int32_t>(renderer, 0x19d7a8))
                              + load<std::int32_t>(renderer, 0x19d8ac);
    const auto light_count = lights ? std::clamp<std::int64_t>(queued_lights, 0, 16) : 0;
    for (int i = 0; i < light_count; ++i) {
        gpu.viewport(gpu.user, float((i & 3) * 320), float((i >> 2) * 180), 320, 180);
        gpu.draw_range(gpu.user, gpu.bin_start(gpu.user, 35) + lights[i].start, lights[i].count);
    }
    if (light_count) gpu.viewport(gpu.user, 0, 0, 320, 180);
    clear(0x6a0); target(0x6a0); atlas(); pipeline(0xe28); bin(22);
    clear(0x6b8);
    // Retain authored backdrop geometry and the UV masks used by scene models.
    clear(0x6a8); clear(0x6b0);
    atlas();
    if (count(52) != 0) { target(0x6a8); pipeline(0xe28); bin(52); }
    target(0x6b0); pipeline(0xd68); bin(51);
    clear(0x680); target(0x680);
    // The additive atlas pass contributes nothing for finite, zero-colored triangles.
    if (!draw_visible_bin34(gpu, geometry)) bin(34);
    clear(0x6d8);
    if (count(34) > 0) {
        texture(0, 0x680); texture(4, 0x6e8); texture(7, 0x6b8); texture(9, 0x6c0);
        target(0x6d8); pipeline(0xce8); draw();
    }
    if (180.0f > load<float>(renderer, 0x588)) {
        texture(2, 0x6d0); target(0x6d8); pipeline(0xd08); draw();
    }
    if (load<std::uint8_t>(renderer, 0x19d9d4) & 4) {
        texture(2, 0x6d0); target(0x6d8); pipeline(0xd28); draw();
    }
    clear(0x6b8);
    const bool inverted = count(49) > 0 || count(50) > 0;
    if (inverted) {
        clear(0x6c8); target(0x6c8); atlas(); pipeline(0xd48); bin(49);
        pipeline(0xe48); bin(50);
    }

    texture(1, 0x6a0); texture(2, 0x6d0); texture(3, 0x6b8);
    texture(4, 0x6e8); texture(5, 0x6e0); texture(7, 0x6d8); texture(9, 0x6c0);
    clear(0x6f0); target(0x6f0);
    texture(0, 0x690); pipeline(0xc08); draw(); // Compact543 material.
    atlas(); pipeline(0xd68); bin(7);
    pipeline(0xc08); bin(8);
    // Background materials sample queued lights separately; gather them only afterward.
    texture(0, 0x6c0); target(0x6a0); pipeline(0xf08);
    // An empty gather adds zero RGB to the already opaque light mask.
    if (light_count) draw();
    target(0x6f0);
    // Room-authored procedural structures are scenery, independent of effects quality.
    if (load<std::uint8_t>(renderer, 0x19d9d4) & 8) {
        texture(0, 0x6a0); target(0x688); pipeline(0xf48); draw();
    }
    texture(1, 0x6b8); texture(9, 0x6c0); texture(0, 0x688);
    if (load<std::uint8_t>(renderer, 0x19d9d4) & 16) {
        target(0x6f0); pipeline(0xf28); draw();
    }
    texture(7, 0x6d8); target(0x6f0);
    texture(0, 0x688); pipeline(0xec8); draw();
    atlas(); pipeline(0xee8); bin(21); // Compact585: no scene feedback.

    // Keep canonical foreground/player sprite ordering and authored tint.
    texture(1, 0x6a0);
    pipeline(0xbe8); bin(9);
    pipeline(0xd68); bin(10);
    pipeline(0xbc8); bin(11);
    pipeline(0xbe8); bin(12);
    pipeline(0xd68); bin(13);
    if (count(14) > 0) {
        // Use the summed lights for the original player material.
        texture(1, 0x6a0);
        aw_renderer_compact_active(0);
        pipeline(0xbe8); bin(14);
        aw_renderer_compact_active(1);
        texture(1, 0x6a0);
    }
    pipeline(0xd48); bin(15);
    pipeline(0xd68); bin(16);
    pipeline(0xbe8); bin(17); optional_geometry();
    pipeline(0xbc8); bin(20);
    pipeline(0xd68); bin(18);
    texture(1, 0x6a0); pipeline(0xb88); draw();
    if (count(52) > 0) {
        clear(0x6e0); texture(0, 0x6b0); texture(2, 0x6f0); texture(3, 0x6a8);
        // On a cleared target, shader583 source-over/MAX-alpha is idempotent.
        target(0x6e0); pipeline(0xb48); draw();
        texture(0, 0x6e0); target(0x6f0); pipeline(0xe08); draw();
    }
    texture(3, 0x6a8);
    atlas(); pipeline(0xb28); bin(32);
    pipeline(0xd68); bin(27);
    pipeline(0xe68); bin(25);
    pipeline(0xae8); draw(); // Original584 authored visibility modulation.
    atlas(); pipeline(0xee8); bin(28);

    // Overlay art is reused only after its original backdrop was consumed.
    clear(0x688); target(0x688); atlas(); pipeline(0xd48); bin(29);
    target(0x6f0); texture(0, 0x688); pipeline(0xde8);
    // Warping a zero RGBA overlay is neutral only for finite coordinates.
    if (count(29) > 0 || !finite_overlay_coordinates(renderer)) draw();
    if (count(33) > 0) {
        constants(1, 0x788); clear(0x688); target(0x688); atlas();
        texture(2, 0x6f0); pipeline(0xb08); bin(33);
        constants(1, 0x780);
    }
    std::uintptr_t current = handle(0x6f0), alternate = handle(0x680);
    auto post = [&](std::size_t selected) {
        gpu.bind_texture(gpu.user, 0, current, 0);
        gpu.bind_target(gpu.user, alternate);
        pipeline(selected); draw();
        std::swap(current, alternate);
    };
    gpu.bind_target(gpu.user, current); atlas(); pipeline(0xd68); bin(30);
    if (180 > load<float>(renderer, 0x588)) {
        gpu.clear_target(gpu.user, alternate);
        post(0xac8); // Original reflection.
    }
    if (count(33) > 0) {
        gpu.bind_target(gpu.user, current); texture(0, 0x688); pipeline(0xde8); draw();
    }
    gpu.bind_target(gpu.user, current); atlas(); pipeline(0xd48); bin(31);
    if (!(0 >= load<float>(renderer, 0x574))) post(0xa88);
    if (load<std::uint32_t>(renderer, 0x578) != 1) post(0xaa8);
    post(0xa68); // Original552 grading always remains.
    if (inverted) {
        texture(1, 0x6c8);
        post(0xa48);
    }
    const std::uint32_t zero = 0;
    std::memcpy(static_cast<std::byte*>(renderer) + 0x19d7a8, &zero, 4);
    std::memcpy(static_cast<std::byte*>(renderer) + 0x19d8ac, &zero, 4);
    return current;
}
}
