#version 310 es
precision highp float;
precision highp int;
layout(std140,binding=0) uniform FrameConstants { vec4 frame[87]; };
uniform highp sampler2D shadow_mask;
uniform highp sampler2D foreground_lights;
uniform highp sampler2D visibility;
uniform highp sampler2D foreground;
layout(location=2) in vec2 uv;
layout(location=0) out vec4 result;
void main() {
    vec3 masked_light=texture(shadow_mask,uv).rgb;
    vec3 emitted_light=texture(foreground_lights,uv).rgb;
    vec4 coverage=texture(visibility,uv);
    bool strong_foreground=coverage.z>=0.7874000072479248046875;
    float ambient_gate=strong_foreground?0.0:1.0;
    float light_scale=strong_foreground?0.0500000007450580596923828125:1.0;
    vec3 gated_ambient=(0.3499999940395355224609375>=coverage.x)?vec3(0.0):
        ambient_gate*(frame[78].rgb*frame[86].xxx);
    vec4 color=texture(foreground,uv);
    vec3 illumination=frame[78].rgb*frame[79].rgb+
        ((light_scale*masked_light+emitted_light)+gated_ambient);
    result=vec4(illumination*color.rgb,color.a);
}
