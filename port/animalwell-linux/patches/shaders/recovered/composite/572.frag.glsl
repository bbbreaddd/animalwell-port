#version 310 es
precision highp float;
precision highp int;
layout(location=2) in vec2 uv;
layout(location=0) out vec4 result;
uniform vec2 fragment_y;
vec2 pixel_position() { return vec2(gl_FragCoord.x,fragment_y.x+fragment_y.y*gl_FragCoord.y); }
float saturate_original(float value) { return clamp(isnan(value)?0.0:value,0.0,1.0); }
vec3 saturate_original(vec3 value) { return clamp(mix(value,vec3(0.0),isnan(value)),0.0,1.0); }
layout(std140,binding=0) uniform TargetConstants { vec4 target_size; };
uniform highp sampler2D sprite_texture,shadow_mask,uv_mask;
layout(location=1) in vec4 vertex_color;
void main() {
    vec4 texel=texture(sprite_texture,uv);
    if (all(equal(texel.rgb,vec3(0.0,1.0,1.0)))) discard;
    vec2 screen=pixel_position()/target_size.xy;
    if (texture(uv_mask,screen).g<0.5 && 0.670000016689300537109375<dot(texture(shadow_mask,screen).rgb,vec3(0.2125999927520751953125,0.715200006961822509765625,0.072200000286102294921875)))
        result=vec4(0.1,0.1,0.1,1.0);
    else result=texel*vertex_color;
}
