#version 310 es
precision highp float;
precision highp int;
layout(std140, binding=0) uniform FluidConstants { vec4 constants[86]; };
uniform highp sampler2D velocity_texture;
uniform highp sampler2D dye_texture;
layout(location=2) in vec2 uv;
layout(location=0) out vec4 result;
void main() {
    vec2 dimensions=constants[85].xy;
    vec2 velocity=texture(velocity_texture,uv).xy;
    vec2 previous_pixel=uv*dimensions-velocity*0.01666666753590106964111328125;
    if (any(lessThan(previous_pixel,vec2(0.5))) ||
        any(greaterThan(previous_pixel,dimensions-vec2(0.5)))) {
        result=vec4(0.0);
    } else {
        result=texture(dye_texture,previous_pixel/dimensions);
    }
}
