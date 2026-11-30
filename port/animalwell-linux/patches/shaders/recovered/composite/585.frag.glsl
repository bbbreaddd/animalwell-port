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
uniform highp sampler2D scene_texture,shadow_mask,foreground_lights;
layout(location=1) in vec4 vertex_color;
void main() {
    vec2 pixel=pixel_position();
    float time=frame[87].x;
    float side_wave=(sin(-pixel.y*0.20000000298023223876953125+(time*13.0+pixel.x*2.7000000476837158203125))+sin(-pixel.y*0.300000011920928955078125+(time*23.0+pixel.x)))*0.5+0.5;
    if (side_wave*0.125+0.875<uv.x || uv.x<side_wave*0.125) discard;
    float top_wave=(sin(-(time*10.0))+sin(-pixel.x*0.5+time*5.0))*0.5+0.5;
    if (uv.y<top_wave*0.125) discard;
    float ripple=sin(pixel.y*0.25+time*-3.0)*0.800000011920928955078125+
        (sin(-time*11.0+dot(pixel,vec2(2.099999904632568359375,0.0625)))+
        (sin(-time*13.69999980926513671875+(pixel.y*0.25+pixel.x*2.7999999523162841796875))+sin(pixel.x)));
    float highlight=uv.y<top_wave*0.1875 || -1.5>=ripple?1.0:0.0;
    vec2 light_uv=(vec2(ripple+pixel.x,ripple)+vec2(4.0,pixel.y))/target_size.xy;
    float refraction=(sin(pixel.x*7.0+time*24.299999237060546875)+
        (sin(time*19.200000762939453125+pixel.x*3.0)+sin(time*7.0+pixel.x*10.0)))*0.5;
    vec3 sample_color=texture(scene_texture,(vec2(0.0,refraction)+pixel)/target_size.xy).rgb;
    vec3 base=(-sample_color*vec3(0.800000011920928955078125,0.800000011920928955078125,1.0)+vec3(0.20000000298023223876953125,0.20000000298023223876953125,1.0))*0.012500000186264514923095703125+
        sample_color*vec3(0.800000011920928955078125,0.800000011920928955078125,1.0);
    if (uv.x<0.125 || 0.875<uv.x) {
        base=(frame[78].rgb*vec3(0.4000000059604644775390625,0.4000000059604644775390625,1.0)-sample_color)*0.25+sample_color;
        highlight=1.0;
    }
    vec3 light=(texture(shadow_mask,light_uv).rgb+texture(foreground_lights,light_uv).rgb)*(frame[78].rgb+frame[79].rgb);
    result=vec4((light*highlight+base)*vertex_color.rgb,1.0);
}
