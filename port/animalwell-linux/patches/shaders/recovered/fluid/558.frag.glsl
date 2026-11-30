#version 310 es
precision highp float;
precision highp int;
layout(std140, binding=0) uniform FluidConstants { vec4 constants[86]; };
uniform highp sampler2D velocity_texture;
uniform highp sampler2D boundary_texture;
layout(location=2) in vec2 uv;
layout(location=0) out vec4 result;
void main() {
    if (texture(boundary_texture,uv).r<0.85000002384185791015625) {
        result=vec4(0.0);
        return;
    }
    vec2 dimensions=constants[85].xy;
    vec2 velocity=texture(velocity_texture,uv).xy;
    vec2 previous_uv=(uv*dimensions-velocity*0.01666666753590106964111328125)/dimensions;
    result=texture(velocity_texture,previous_uv);
}
