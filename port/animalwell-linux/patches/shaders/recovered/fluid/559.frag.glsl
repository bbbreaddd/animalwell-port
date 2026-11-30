#version 310 es
precision highp float;
precision highp int;
layout(std140, binding=0) uniform FluidConstants { vec4 constants[86]; };
uniform highp sampler2D velocity_texture;
uniform highp sampler2D boundary_texture;
layout(location=2) in vec2 uv;
layout(location=0) out float divergence;
void main() {
    vec2 half_cell=vec2(0.5)/constants[85].xy;
    vec2 left=uv-vec2(half_cell.x,0.0), right=uv+vec2(half_cell.x,0.0);
    vec2 down=uv-vec2(0.0,half_cell.y), up=uv+vec2(0.0,half_cell.y);
    float vx_right=texture(velocity_texture,right).x;
    vx_right=texture(boundary_texture,right).r<0.85000002384185791015625 ? 0.0 : vx_right;
    float vx_left=texture(velocity_texture,left).x;
    vx_left=texture(boundary_texture,left).r<0.85000002384185791015625 ? 0.0 : vx_left;
    float vy_up=texture(velocity_texture,up).y;
    vy_up=texture(boundary_texture,up).r<0.85000002384185791015625 ? 0.0 : vy_up;
    float vy_down=texture(velocity_texture,down).y;
    vy_down=texture(boundary_texture,down).r<0.85000002384185791015625 ? 0.0 : vy_down;
    divergence=((vy_up-vy_down)+(vx_right-vx_left))*0.5;
}
