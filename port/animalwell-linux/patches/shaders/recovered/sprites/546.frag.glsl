#version 310 es
precision highp float;
uniform highp sampler2D atlas_texture;
layout(location=1) in vec4 vertex_color;
layout(location=2) in vec2 uv;
layout(location=0) out vec4 color;
void main() {
    if (all(equal(texture(atlas_texture,uv).rgb,vec3(0.0,1.0,1.0)))) discard;
    color=vertex_color;
}
