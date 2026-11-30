#version 310 es
precision highp float;
precision highp int;
layout(std140, binding=0) uniform FluidConstants { vec4 constants[90]; };
uniform highp sampler2D sprite_texture;
layout(location=1) in vec4 vertex_color;
layout(location=2) in vec2 uv;
layout(location=0) out vec4 result;
void main() {
    if (all(equal(texture(sprite_texture,uv).rgb,vec3(0.0,1.0,1.0)))) discard;
    vec2 direction=clamp(vertex_color.xy*1.0039370059967041015625,0.0,1.0)*2.0-1.0;
    result=vec4(direction*constants[89].z*20.0,0.0,1.0);
}
