#version 310 es
precision highp float;
uniform highp sampler2D scene_texture;
uniform highp sampler2D inversion_mask;
layout(location=2) in vec2 uv;
layout(location=0) out vec4 result;
void main() {
    vec3 mask=texture(inversion_mask,uv).rgb;
    result=texture(scene_texture,uv);
    float dark=1.0-dot(result.rgb,vec3(0.2599999904632568359375,0.680000007152557373046875,0.0599999986588954925537109375));
    float monochrome=0.800000011920928955078125<exp2(log2(abs(dark))*2.2000000476837158203125) ? 1.0 : 0.0;
    if (any(notEqual(mask,vec3(0.0,1.0,1.0)))) result.rgb=vec3(monochrome);
}
