#version 310 es
precision highp float;
precision highp int;
layout(std140,binding=0) uniform FrameConstants {
    vec4 frame[88];
};
uniform vec2 aw_fragment_y,aw_fragment_scale;
uniform int aw_active_lights;
layout(location=2) in vec2 uv;
layout(location=1) in vec4 vertex_color;
layout(location=0) out vec4 result;
vec2 pixel_position() {
    return vec2(gl_FragCoord.x*aw_fragment_scale.x,aw_fragment_y.x+aw_fragment_y.y*gl_FragCoord.y*aw_fragment_scale.y);
}
float lamp() {
    vec3 light=frame[46].xyz;
    vec2 delta=pixel_position()-light.xy;
    float v=aw_active_lights>0 && light.z>0.0?max(1.0-dot(delta,delta)/max(light.z*light.z,1.0),0.0):0.0;
    return v*v;
}
vec3 authored_light() {
    if (aw_active_lights <= 0) return vec3(0.0);
    return lamp() * frame[62].rgb;
}
vec3 glow(vec3 art) {
    float green=max(art.g-max(art.r,art.b),0.0);
    return vec3(0.10,0.65,0.45)*green;
}
uniform highp sampler2D sprite_texture;
void main(){
    vec4 art=texture(sprite_texture,uv);
    if(all(equal(art.rgb,vec3(0,1,1))))discard;
    vec4 tinted=art*vertex_color;
    vec3 ambient=frame[78].rgb*(0.75+0.125*(frame[79].rgb+frame[80].rgb));
    vec3 light=clamp(0.5*ambient+authored_light()*0.60,0.0,1.5);
    result=vec4(tinted.rgb*light+glow(tinted.rgb),tinted.a);
}
