#version 310 es
precision highp float;
precision highp int;
layout(location=2) in vec2 uv;
layout(location=0) out vec4 result;
uniform vec2 fragment_y;
vec2 pixel_position() { return vec2(gl_FragCoord.x,fragment_y.x+fragment_y.y*gl_FragCoord.y); }
float saturate_original(float value) { return clamp(isnan(value)?0.0:value,0.0,1.0); }
vec3 saturate_original(vec3 value) { return clamp(mix(value,vec3(0.0),isnan(value)),0.0,1.0); }
uniform highp sampler2D sprite_texture,scene_texture;
layout(location=1) in vec4 vertex_color;
void main() {
    vec4 texel=texture(sprite_texture,uv);
    if (all(equal(texel.rgb,vec3(0.0,1.0,1.0)))) discard;
    vec3 scene=texture(scene_texture,pixel_position()*vec2(0.00312500004656612873077392578125,0.0055555556900799274444580078125)).rgb;
    float amount=saturate_original(dot(scene,vec3(0.2125999927520751953125,0.715200006961822509765625,0.072200000286102294921875))*5.0);
    if (texel.b==1.0) texel.rgb=((vec3(-amount)+vec3(1.0))+texel.rgb);
    result=texel*vertex_color;
}
