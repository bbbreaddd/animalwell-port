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
layout(std140,binding=1) uniform TargetConstants { vec4 target_size; };
uniform highp sampler2D uv_light,uv_mask,scene_texture,visibility,shadow_mask;
void main() {
    vec4 light=texture(uv_light,uv);
    if (all(equal(light.rgb,vec3(0.0,1.0,1.0)))) discard;
    vec2 screen=pixel_position()/target_size.xy;
    vec2 phase=uv*30.0+frame[87].xx;
    vec2 wave=(sin(phase)+sin(-(phase*3.9001562595367431640625)))+cos(phase*0.114000000059604644775390625+3.7000000476837158203125);
    vec2 warped=(wave+wave)/target_size.xy+screen;
    if (0.25<texture(uv_mask,warped).r) {
        vec4 cover=texture(visibility,screen);
        light.a=min(min(1.0-cover.a,min(light.a,0.89999997615814208984375)),1.0-cover.b);
        vec4 filtered=(light*texture(shadow_mask,warped)-light)*0.949999988079071044921875+light;
        float luma=dot(texture(scene_texture,screen).rgb,vec3(0.2125999927520751953125,0.715200006961822509765625,0.072200000286102294921875));
        vec3 false_color=saturate_original((luma*luma*vec3(2.0,0.20000000298023223876953125,0.25)+vec3(0.0,0.0,0.75))*luma);
        false_color=saturate_original((luma-0.800000011920928955078125)*5.0*(vec3(0.0,1.5,0.00999999977648258209228515625)-false_color)+false_color);
        result=vec4(filtered.a*(filtered.rgb-false_color)+false_color,1.0);
    } else result=vec4(0.0,0.0,0.0,0.699999988079071044921875);
}
