#version 310 es
precision highp float;
precision highp int;
layout(std140,binding=8) uniform ViewportConstants { vec4 viewport; };
layout(std140,binding=9) uniform AtlasConstants { ivec4 atlas_dimensions; };
uniform float clip_y;
layout(location=0) in vec4 position_texel;
layout(location=1) in vec4 tint;
layout(location=1) out vec4 vertex_color;
layout(location=2) out vec2 uv;
void main() {
    vec2 pixel_scale=vec2(2.0,-2.0)/viewport.xy;
    vec2 atlas_scale=vec2(1.0)/vec2(atlas_dimensions.xy);
    vec2 position=position_texel.xy*pixel_scale+vec2(-1.0,1.0);
    gl_Position=vec4(position.x,position.y*clip_y,0.0,1.0);
    uv=position_texel.zw*atlas_scale;
    vertex_color=tint;
}
