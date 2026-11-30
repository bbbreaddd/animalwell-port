#version 310 es
precision highp float;
uniform highp sampler2D source_texture;
layout(location=1) in vec4 vertex_color;
layout(location=2) in vec2 uv;
layout(location=0) out vec4 result;
void main() { result=texture(source_texture,uv)*vertex_color; }
