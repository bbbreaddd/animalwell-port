#version 310 es
precision highp float;
precision highp int;
uniform highp sampler2D source_dimensions;
uniform highp sampler2D source_texture;
layout(location=2) in vec2 uv;
layout(location=0) out vec4 result;
vec4 sample_at(float offset,float step_size) {
    vec2 bounded_uv=clamp(uv+vec2(offset*step_size,0.0),vec2(0.5*step_size),vec2(1.0-0.5*step_size));
    return texture(source_texture,bounded_uv);
}
void main() {
    float step_size=1.0/float(textureSize(source_dimensions,0).x);
    vec4 sum=sample_at(-2.0,step_size)*0.0606260001659393310546875;
    sum=sample_at(-3.0,step_size)*0.00597999989986419677734375+sum;
    sum=sample_at(-1.0,step_size)*0.24184300005435943603515625+sum;
    sum=sample_at(0.0,step_size)*0.38310301303863525390625+sum;
    sum=sample_at(1.0,step_size)*0.24184300005435943603515625+sum;
    sum=sample_at(2.0,step_size)*0.0606260001659393310546875+sum;
    sum=sample_at(3.0,step_size)*0.00597999989986419677734375+sum;
    result=clamp(sum,0.0,1.0);
}
