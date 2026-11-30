#version 310 es
precision highp float;
precision highp int;
layout(location=2) in vec2 uv;
layout(location=0) out vec4 result;
uniform vec2 fragment_y;
vec2 pixel_position() { return vec2(gl_FragCoord.x,fragment_y.x+fragment_y.y*gl_FragCoord.y); }
float saturate_original(float value) { return clamp(isnan(value)?0.0:value,0.0,1.0); }
vec3 saturate_original(vec3 value) { return clamp(mix(value,vec3(0.0),isnan(value)),0.0,1.0); }
layout(std140,binding=0) uniform FrameConstants { vec4 frame[81]; };
uniform highp sampler2D sprite_texture,visibility,shadow_mask,foreground_lights;
layout(location=1) in vec4 vertex_color;
void main() {
    vec4 texel=texture(sprite_texture,uv);
    if (all(equal(texel.rgb,vec3(0.0,1.0,1.0)))) discard;
    vec2 screen=pixel_position()*vec2(0.00312500004656612873092578125,0.0055555556900799274444580078125);
    vec4 cover=texture(visibility,screen);
    vec4 tinted=texel*vertex_color;
    vec3 emitted=texture(foreground_lights,screen).rgb;
    float visibility_scale=(-cover.a+cover.b)*0.5+cover.a>=0.40939998626708984375 || 0.375>=cover.r ? 0.5:1.0;
    vec3 ambient=(frame[78].rgb*((-frame[79].rgb+frame[80].rgb)*0.5+frame[79].rgb)-frame[78].rgb)*0.25+frame[78].rgb;
    vec3 light=visibility_scale*(texture(shadow_mask,screen).rgb+ambient)+emitted;
    light=min(max(mix(light,vec3(0.0),isnan(light)),vec3(0.0)),vec3(1.5));
    result=vec4(tinted.rgb*light,tinted.a);
}
