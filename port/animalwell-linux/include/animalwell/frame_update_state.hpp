#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
namespace animalwell {
struct FrameInputApi {
    void* user;
    std::uint8_t (*poll)(void*);
    void (*position)(void*,float,float);
};
struct FrameAudioApi {
    void* user;
    void (*set_voice)(void*,std::uintptr_t,float);
    void (*set_bus)(void*,std::uint32_t,float);
};
enum class FrameInputQuery { d800,d880,d940,d9c0,d540,d5c0,d640,d6c0 };
struct FrameUpdateStateCallbacks {
    void* user;
    void (*set_current_scene)(void*,void*);
    void* (*current_scene)(void*);
    FrameInputApi (*input_context)(void*);
    FrameAudioApi (*audio_context)(void*);
    std::uint32_t (*sample_644c0)(void*);
    void (*apply_6e310)(void*,std::uint32_t);
    void (*voice_71510)(void*,std::uintptr_t,float);
    void (*voice_71540)(void*,std::uintptr_t,float,float);
    std::uint32_t (*current_room)(void*);
    void (*update_mode)(void*,std::uint32_t,void*);
    std::uint8_t (*input_query)(void*,FrameInputQuery);
    const char* const* achievement_names;
    void (*achievement)(void*,std::uint32_t,const char*);
    void (*logical_size)(void*,std::array<std::uint32_t,4>&);
    void (*reset_9a6c0)(void*,void*);
    std::uint16_t (*read_9a7e0)(void*,void*);
    std::uint8_t (*query_1b790)(void*);
    std::uint16_t (*read_1016e0)(void*,void*);
    void (*update_71b60)(void*,void*,bool,bool,bool);
    std::uint32_t (*backdrop)(void*,std::uint32_t);
    std::uint32_t (*lighting)(void*,std::uint32_t);
    const std::uint32_t* (*palette)(void*,std::uint32_t);
    const std::uint8_t* (*unlock_asset)(void*,std::uint32_t,const char*);
    void (*asset_754b0)(void*,std::uint8_t,std::uint32_t,std::uint32_t);
    std::uintptr_t (*asset_74ae0)(void*,std::uint32_t,std::uint32_t);
};
struct FrameUpdatePrelude {
    void* scene;
    std::uint32_t room;
    std::uint32_t backdrop;
    const std::uint32_t* palette;
    std::array<std::uint32_t,4> scratch;
};
// Recover the non-rendering phases of F140060a00. Every scene is writable
// through +0x46b5cc. inverted_state supplies 0x8958 readable/writable bytes
// in storage disjoint from all scene allocations.
// Callbacks may rebind current_scene; the initial scene and cached render scene
// retain their distinct original roles. Scratch is supplied explicitly because
// the original logical-size callback only initializes its first eight bytes.
FrameUpdatePrelude frame_update_prelude(const FrameUpdateStateCallbacks&,void* initial_scene,
    std::uint8_t* inverted_state,std::array<std::uint32_t,4> scratch);
void frame_update_cleanup(const FrameUpdateStateCallbacks&,void* render_scene,
    std::uint8_t* inverted_state);
}
