#version 310 es
precision highp float;
precision highp int;
layout(std140, binding=0) uniform FluidConstants { vec4 constants[86]; };
uniform highp sampler2D velocity_texture;
uniform highp sampler2D pressure_texture;
uniform highp sampler2D boundary_texture;
layout(location=2) in vec2 uv;
layout(location=0) out vec4 result;
void main() {
    if (texture(boundary_texture,uv).r<0.85000002384185791015625) {
        result=vec4(0.0);
        return;
    }
    vec2 half_cell=vec2(0.5)/constants[85].xy;
    float left=texture(pressure_texture,uv-vec2(half_cell.x,0.0)).r;
    float right=texture(pressure_texture,uv+vec2(half_cell.x,0.0)).r;
    float down=texture(pressure_texture,uv-vec2(0.0,half_cell.y)).r;
    float up=texture(pressure_texture,uv+vec2(0.0,half_cell.y)).r;
    result=texture(velocity_texture,uv);
    result.xy-=vec2(right-left,up-down);
}
