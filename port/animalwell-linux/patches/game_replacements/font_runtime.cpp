#include "animalwell/font_runtime.hpp"
#include "animalwell/graphics_wrappers.hpp"
#include "animalwell/render_state.h"
#include <bit>
#include <cstring>
namespace animalwell {
namespace {
template<class T> T read(const void* p,std::size_t offset) {
    T value;std::memcpy(&value,static_cast<const std::byte*>(p)+offset,sizeof(value));return value;
}
std::int32_t add(std::int32_t a,std::int32_t b) {
    return std::bit_cast<std::int32_t>(std::uint32_t(a)+std::uint32_t(b));
}
std::int32_t subtract(std::int32_t a,std::int32_t b) {
    return std::bit_cast<std::int32_t>(std::uint32_t(a)-std::uint32_t(b));
}
const FontRuntimeGlyph& glyph(const FontRuntime& font,std::uint16_t code) {
    auto index=font.lookup[code];
    if(!index || font.glyph_count<=index)index=font.lookup[0xfffd];
    return font.glyphs[index];
}
void select(void* scene,std::size_t offset,std::int32_t value) {
    std::memcpy(static_cast<std::byte*>(scene)+offset,&value,sizeof(value));
}
}
void font_select(void* scene,std::int32_t index) noexcept {select(scene,0x466b70,index);}
void font_select_control_bank(void* scene,std::int32_t index) noexcept {select(scene,0x3e6b08,index);}
const FontRuntime* font_current(const void* scene) noexcept {
    const auto index=read<std::int32_t>(scene,0x466b70);
    const auto offset=std::int64_t(index)*std::int64_t(sizeof(FontRuntime))+0x3e6b10;
    return reinterpret_cast<const FontRuntime*>(reinterpret_cast<std::uintptr_t>(scene)+std::uint64_t(offset));
}
FontRuntime* font_current(void* scene) noexcept {
    return const_cast<FontRuntime*>(font_current(static_cast<const void*>(scene)));
}
std::int32_t font_text_width(const void* scene,const std::uint16_t* text) noexcept {
    if(!text)return 0;
    const auto& font=*font_current(scene);
    std::int32_t line=0,maximum=0;
    for(;*text;++text) {
        if(*text==10) {line=0;continue;}
        line=add(line,glyph(font,*text).width);
        if(line>=maximum)maximum=line;
        line=add(line,font.spacing);
    }
    return maximum;
}
std::uint32_t font_control_code(std::uint32_t action,std::uint8_t style) noexcept {
    return std::uint8_t(action)+(style<4?127u+9u*style:136u);
}
void font_draw_text(AwGeometryState& geometry,const void* scene,std::int32_t x,std::int32_t y,
                    const std::uint16_t* text) {
    if(!text)return;
    aw_render_bin_push(&geometry,add(read<std::int32_t>(scene,0x466b70),43));
    const auto& font=*font_current(scene);
    y=add(y,font.baseline);
    auto cursor=x;
    for(;*text;++text) {
        if(*text==10) {cursor=x;y=add(y,std::bit_cast<std::int16_t>(font.lookup[0xffff]));continue;}
        const auto& entry=glyph(font,*text);
        graphics_integer_quad(&geometry,cursor,add(y,entry.offset_y),entry.width,entry.height,
                              entry.x,entry.y,entry.width,entry.height,0);
        cursor=add(add(cursor,entry.width),font.spacing);
    }
    aw_render_bin_pop(&geometry);
}
void font_draw_control(const FontControlCallbacks& cb,AwGeometryState& geometry,
                       std::int32_t right,std::int32_t y,std::uint32_t action) {
    const auto style=read<std::uint8_t>(cb.current_scene(cb.user),0x466b74);
    const auto code=font_control_code(action,style);
    constexpr std::array<std::uint16_t,9> keys{4096,8192,16384,32768,16,32,0,256,512};
    const auto key_index=static_cast<std::uint8_t>(static_cast<std::uint8_t>(action)-1);
    const auto held=cb.button_held(cb.user,key_index<keys.size()?keys[key_index]:0);
    aw_render_attribute_push(&geometry,std::bit_cast<std::int32_t>(held?0xff969696u:0xffffffffu));
    const auto* scene=cb.current_scene(cb.user);
    const auto bank=read<std::int32_t>(scene,0x3e6b08);
    const auto offset=std::int64_t(bank)*0x804+0x3e5b00+std::uint8_t(code)*8;
    const auto* entry=reinterpret_cast<const std::byte*>(reinterpret_cast<std::uintptr_t>(scene)+std::uint64_t(offset));
    const auto width=read<std::int16_t>(entry,4),height=read<std::int16_t>(entry,6);
    graphics_integer_quad(&geometry,subtract(right,width>0?width:0),y,width,height,
                          read<std::int16_t>(entry,0),read<std::int16_t>(entry,2),width,height,0);
    aw_render_attribute_pop(&geometry);
}
void font_draw_notice(const FontControlCallbacks& cb,AwGeometryState& geometry,
                      const std::uint16_t* text,const std::uint8_t* action) {
    const auto* scene=cb.current_scene(cb.user);
    if(read<std::uint8_t>(scene,0xa84b4)&1)return;
    aw_render_attribute_push(&geometry,std::bit_cast<std::int32_t>(0xff000000u));
    const auto half=font_text_width(scene,text)/2;
    font_draw_text(geometry,scene,subtract(160,half),166,text);
    aw_render_attribute_set(&geometry,-1);
    font_draw_text(geometry,scene,subtract(160,half),167,text);
    if(action) {
        aw_render_bin_push(&geometry,41);
        font_draw_control(cb,geometry,subtract(158,half),167,*action);
        aw_render_bin_pop(&geometry);
    }
    aw_render_attribute_pop(&geometry);
}
}
