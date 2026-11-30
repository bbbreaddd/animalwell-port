#version 310 es
precision highp float;
precision highp int;
layout(location=2) in vec2 uv;
layout(location=0) out vec4 result;
uniform vec2 fragment_y;
vec2 pixel_position() { return vec2(gl_FragCoord.x,fragment_y.x+fragment_y.y*gl_FragCoord.y); }
float saturate_original(float value) { return clamp(isnan(value)?0.0:value,0.0,1.0); }
vec3 saturate_original(vec3 value) { return clamp(mix(value,vec3(0.0),isnan(value)),0.0,1.0); }
layout(std140,binding=0) uniform FrameConstants { vec4 frame[88]; };
layout(std140,binding=1) uniform WaveConstants { vec4 wave; };
uniform highp sampler2D source_texture;
void main() {
    float span=wave.x+wave.x;
    float right=saturate_original((-(-wave.x*2.0+1.0)+uv.x)/span);
    float left=saturate_original(uv.x/span);
    float edge=min(left,1.0-right);
    float shifted=(edge*wave.x)*sin(wave.y*uv.y+frame[87].x)+uv.x;
    result=texture(source_texture,vec2(shifted,uv.y));
}
