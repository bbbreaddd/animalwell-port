#include "animalwell/frame_renderer.hpp"
#include <cstddef>
#include <cstring>

namespace animalwell {
void render_frame(const FrameCallbacks& cb, void* renderer, const FrameInputs& in) {
    static_assert(sizeof(std::uintptr_t) == 8);
    auto* bytes = static_cast<std::byte*>(renderer);
    auto handle = [&](std::size_t at) {
        std::uintptr_t value;
        std::memcpy(&value,bytes+at,sizeof(value));
        return value;
    };
    auto pipeline = [&](std::size_t at) {
        cb.bind_pipeline(cb.user,handle(at+8));
        std::uint32_t state;
        std::memcpy(&state,bytes+at,sizeof(state));
        cb.set_state(cb.user,state);
    };
    auto texture = [&](std::size_t at, std::uint32_t slot) {
        cb.bind_texture(cb.user,slot,handle(at),0);
    };
    auto draw_bin = [&](std::uint32_t bin) {
        const auto count = cb.vertex_count(cb.user,bin);
        if (count > 0) {
            const auto start = cb.vertex_start(cb.user,bin);
            cb.draw_range(cb.user,start,count);
        }
    };
    auto* output = cb.begin_geometry(cb.user);
    cb.pack_geometry(cb.user,output);
    cb.end_geometry(cb.user);
    cb.upload_buffer(cb.user,handle(0x760),bytes,0x5b0);
    cb.upload_buffer(cb.user,handle(0x778),bytes+0x5b0,16);
    cb.upload_buffer(cb.user,handle(0x780),bytes+0x5c0,16);
    cb.upload_buffer(cb.user,handle(0x788),bytes+0x5d0,16);
    cb.bind_constant(cb.user,0,handle(0x760));
    cb.bind_constant(cb.user,1,handle(0x778));
    cb.bind_constant(cb.user,2,handle(0x768));
    cb.viewport(cb.user,0.0f,0.0f,320.0f,180.0f);
    auto* flags = reinterpret_cast<unsigned char*>(bytes+0x19d9d4);
    std::uintptr_t scene;
    if ((*flags & 2) == 0) {
        scene = cb.render_scene(cb.user,renderer,in.scene_mode,in.secondary_mode,
                               in.light_ranges,in.incoming_texture,in.effects);
    } else {
        scene = cb.render_credits(cb.user,renderer);
    }
    if (in.draw_map) {
        pipeline(0xe88);
        texture(0x678,0);
        texture(0x620,1);
        cb.draw_fullscreen(cb.user);
        pipeline(0xd48);
        texture(0x600,0);
        cb.bind_constant(cb.user,3,handle(0x608));
        draw_bin(48);
    }
    texture(0x600,0);
    cb.bind_constant(cb.user,3,handle(0x608));
    pipeline(0xd48);
    draw_bin(41);
    for (std::uint32_t bin=43; bin<=46; ++bin) {
        if (cb.vertex_count(cb.user,bin) > 0) {
            texture(0x628+8*(bin-43),0);
            cb.bind_constant(cb.user,3,handle(0x648+8*(bin-43)));
            draw_bin(bin);
        }
    }
    if (cb.vertex_count(cb.user,42) > 0 && handle(0x668) != 0) {
        texture(0x668,0);
        cb.bind_constant(cb.user,3,handle(0x670));
        draw_bin(42);
    }
    texture(0x600,0);
    cb.bind_constant(cb.user,3,handle(0x608));
    pipeline(0xe48);
    draw_bin(47);
    pipeline(0xd48);
    if (*flags & 1) {
        cb.upload_texture(cb.user,handle(0x678),bytes+0xf98,800,528);
        *flags &= 0xfe;
    }
    std::int32_t position[2], size[2];
    cb.presentation_viewport(cb.user,position,size);
    cb.viewport(cb.user,static_cast<float>(position[0]),static_cast<float>(position[1]),
                static_cast<float>(size[0]),static_cast<float>(size[1]));
    std::int32_t drawable[2];
    cb.drawable_size(cb.user,drawable);
    cb.select_backbuffer(cb.user);
    cb.clear_backbuffer(cb.user);
    if (drawable[0] >= 960 && in.filtered_presentation) {
        cb.bind_texture(cb.user,0,scene,1);
        pipeline(0xcc8);
    } else {
        cb.bind_texture(cb.user,0,scene,0);
        pipeline(0xe08);
    }
    cb.draw_fullscreen(cb.user);
}
}
