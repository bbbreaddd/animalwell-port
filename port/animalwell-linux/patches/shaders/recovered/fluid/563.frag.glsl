#version 310 es
precision highp float;
precision highp int;
layout(std140, binding=0) uniform FluidConstants { vec4 constants[86]; };
uniform highp sampler2D pressure_texture;
uniform highp sampler2D divergence_texture;
uniform highp sampler2D boundary_texture;
layout(location=2) in vec2 uv;
layout(location=0) out float pressure;
void main() {
    vec2 cell=vec2(1.0)/constants[85].xy;
    vec2 left=uv-vec2(cell.x,0.0), right=uv+vec2(cell.x,0.0);
    vec2 down=uv-vec2(0.0,cell.y), up=uv+vec2(0.0,cell.y);
    float center=texture(pressure_texture,uv).r;
    float p_left=texture(pressure_texture,left).r;
    p_left=texture(boundary_texture,left).r<0.85000002384185791015625 ? center : p_left;
    float p_right=texture(pressure_texture,right).r;
    p_right=texture(boundary_texture,right).r<0.85000002384185791015625 ? center : p_right;
    float p_down=texture(pressure_texture,down).r;
    p_down=texture(boundary_texture,down).r<0.85000002384185791015625 ? center : p_down;
    float p_up=texture(pressure_texture,up).r;
    p_up=texture(boundary_texture,up).r<0.85000002384185791015625 ? center : p_up;
    pressure=(((p_left+p_right)+p_down)+p_up-texture(divergence_texture,uv).r)*0.25;
}
