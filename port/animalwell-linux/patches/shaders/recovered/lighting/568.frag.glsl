#version 310 es
precision highp float;
precision highp int;
layout(std140,binding=0) uniform FrameConstants { vec4 frame[89]; };
uniform highp sampler2D source_texture;
layout(location=2) in vec2 uv;
layout(location=0) out vec4 result;
void main() {
    float radius=frame[88].y/float(textureSize(source_texture,0).x);
    vec2 step_uv=vec2(radius,0.0);
    result=texture(source_texture,uv+step_uv*3.0)*0.00597999989986419677734375+
        (texture(source_texture,uv+step_uv*2.0)*0.0606260001659393310546875+
        (texture(source_texture,uv+step_uv)*0.24184300005435943603515625+
        (texture(source_texture,uv)*0.38310301303863525390625+
        (texture(source_texture,uv-step_uv)*0.24184300005435943603515625+
        (texture(source_texture,uv-step_uv*3.0)*0.00597999989986419677734375+
         texture(source_texture,uv-step_uv*2.0)*0.0606260001659393310546875)))));
}
