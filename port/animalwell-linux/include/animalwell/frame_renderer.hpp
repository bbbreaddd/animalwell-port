#pragma once
#include <cstdint>

namespace animalwell {
struct FrameInputs {
    std::int32_t scene_mode;
    std::int32_t secondary_mode;
    std::uint8_t draw_map;
    std::uint8_t filtered_presentation;
    std::uintptr_t light_ranges;
    std::uintptr_t incoming_texture;
    std::uint8_t effects;
};

// GPU and game seams used by 0x140104830. Handles and state are opaque.
struct FrameCallbacks {
    void* user;
    void* (*begin_geometry)(void*);
    void (*pack_geometry)(void*, void*);
    void (*end_geometry)(void*);
    void (*upload_buffer)(void*, std::uintptr_t, const void*, std::uint32_t);
    void (*bind_constant)(void*, std::uint32_t, std::uintptr_t);
    void (*viewport)(void*, float, float, float, float);
    std::uintptr_t (*render_scene)(void*, void*, std::int32_t, std::int32_t,
                                   std::uintptr_t, std::uintptr_t, std::uint8_t);
    std::uintptr_t (*render_credits)(void*, void*);
    void (*bind_pipeline)(void*, std::uintptr_t);
    void (*set_state)(void*, std::uint32_t);
    void (*bind_texture)(void*, std::uint32_t, std::uintptr_t, std::uint32_t);
    void (*draw_fullscreen)(void*);
    std::int32_t (*vertex_count)(void*, std::uint32_t);
    std::int32_t (*vertex_start)(void*, std::uint32_t);
    void (*draw_range)(void*, std::int32_t, std::int32_t);
    void (*upload_texture)(void*, std::uintptr_t, const void*, std::uint32_t, std::uint32_t);
    void (*presentation_viewport)(void*, std::int32_t*, std::int32_t*);
    void (*drawable_size)(void*, std::int32_t*);
    void (*select_backbuffer)(void*);
    void (*clear_backbuffer)(void*);
};

// Original renderer layout through byte 0x19d9d4, writable for the map dirty bit.
// The original unused second parameter is omitted. Callback return values other
// than geometry mapping, scene texture and query values are discarded.
void render_frame(const FrameCallbacks&, void* renderer, const FrameInputs&);
}
