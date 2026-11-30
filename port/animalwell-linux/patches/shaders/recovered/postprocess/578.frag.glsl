#version 310 es
precision highp float;
precision highp int;
layout(std140,binding=0) uniform SceneConstants { vec4 constants[88]; };
layout(std140,binding=1) uniform SceneDimensions { vec4 dimensions; };
uniform highp sampler2D scene_texture;
layout(location=2) in vec2 uv;
layout(location=0) out vec4 result;
void main() {
    int block_size=floatBitsToInt(constants[87].z);
    vec2 source_uv=uv;
    if (block_size!=1) {
        if (uv.y>=1.0) { result=vec4(1.0,0.0,0.0,1.0); return; }
        vec2 pixel=uv*dimensions.xy;
        source_uv=(float(block_size)*roundEven(pixel/float(block_size)))/dimensions.xy;
    }
    vec2 texel=vec2(1.0)/dimensions.xy;
    vec2 lower=texel*float(block_size), upper=(-texel)*float(block_size)+1.0;
    result=texture(scene_texture,min(upper,max(source_uv,lower)));
}
