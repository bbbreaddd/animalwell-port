#pragma once
#include "animalwell/geometry_queries.h"
#include <array>
#include <cstddef>
#include <cstdint>
namespace animalwell {
#pragma pack(push,1)
struct FontRuntimeGlyph {
    std::int16_t x,y;
    std::uint8_t width,height,reserved6,offset_y,reserved8,reserved9;
};
#pragma pack(pop)
struct FontRuntime {
    std::int32_t glyph_count;
    std::uint32_t reserved;
    const FontRuntimeGlyph* glyphs;
    std::array<std::uint16_t,65536> lookup;
    std::int16_t baseline,spacing;
    std::uint32_t reserved_tail;
};
static_assert(sizeof(FontRuntimeGlyph)==10);
static_assert(offsetof(FontRuntime,lookup)==0x10);
static_assert(offsetof(FontRuntime,baseline)==0x20010);
static_assert(sizeof(FontRuntime)==0x20018);
struct FontControlCallbacks {
    void* user;
    const void* (*current_scene)(void*);
    std::uint8_t (*button_held)(void*,std::uint16_t mask);
};
// Original scene storage covers 0x466b78, and notices also read +0xa84b4.
// Selectors retain all 32 bits. Current-font lookup has no original bounds check.
void font_select(void* scene,std::int32_t index) noexcept;
void font_select_control_bank(void* scene,std::int32_t index) noexcept;
FontRuntime* font_current(void* scene) noexcept;
const FontRuntime* font_current(const void* scene) noexcept;
// UTF-16 code units are looked up individually. Missing/out-of-range entries
// select lookup[0xfffd] without another bounds check. lookup[0xffff] is also
// the signed newline step. Glyph storage must cover every selected record.
std::int32_t font_text_width(const void* scene,const std::uint16_t* text) noexcept;
// Original 0x1400ff580; arguments use only their low bytes.
std::uint32_t font_control_code(std::uint32_t action,std::uint8_t style) noexcept;
// Geometry arena/stack domains apply. Null text changes no state; empty text
// still pushes/pops its font bin. Font indices 0..3 select bins 43..46.
void font_draw_text(AwGeometryState&,const void* scene,std::int32_t x,std::int32_t y,
                    const std::uint16_t* text);
// The held-button callback may change the scene root, but must preserve the
// geometry root and valid stack depths. Control-bank indices select live 0x804
// byte banks at scene+0x3e5b00. Input tint is scoped; popped scratch is retained.
void font_draw_control(const FontControlCallbacks&,AwGeometryState&,
                       std::int32_t right,std::int32_t y,std::uint32_t action);
void font_draw_notice(const FontControlCallbacks&,AwGeometryState&,
                      const std::uint16_t* text,const std::uint8_t* action);
}
