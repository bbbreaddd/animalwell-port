#version 310 es
precision highp float;
uniform highp sampler2D dye_texture;
layout(location=2) in vec2 uv;
layout(location=0) out vec4 result;
void main() {
    result=texture(dye_texture,uv);
    result.a=max(result.a-0.004999999888241291046142578125,0.0);
}
