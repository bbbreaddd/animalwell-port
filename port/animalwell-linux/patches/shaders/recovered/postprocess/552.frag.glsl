#version 310 es
precision highp float;
precision highp int;
layout(std140,binding=0) uniform SceneConstants { vec4 constants[83]; };
uniform highp sampler2D scene_texture;
layout(location=2) in vec2 uv;
layout(location=0) out vec4 result;
void main() {
    vec4 scene=texture(scene_texture,uv);
    vec3 color=exp2(log2(abs(scene.rgb))*constants[82].rgb);
    float choose_green=color.g>=color.b ? 1.0 : 0.0;
    vec4 pair=choose_green*vec4(color.g-color.b,color.b-color.g,1.0,-1.0)
             +vec4(color.b,color.g,-1.0,0.666666686534881591796875);
    vec4 base=vec4(pair.x,pair.y,pair.w,color.r);
    float choose_red=color.r>=pair.x ? 1.0 : 0.0;
    vec4 ordered=choose_red*(vec4(color.r,pair.y,pair.z,pair.x)-base)+base;
    float delta=ordered.x-min(ordered.y,ordered.w);
    float hue=(ordered.w-ordered.y)/(delta*6.0+1.0000000133514319600180897396058e-10)+ordered.z;
    vec3 wheel=(abs(hue)*vec3(6.0)+vec3(0.0,4.0,2.0))*0.16666667163372039794921875;
    vec3 hue_color=clamp(abs(fract(wheel)*6.0-3.0)-1.0,0.0,1.0);
    float saturation=(delta/(ordered.x+1.0000000133514319600180897396058e-10))*constants[82].w;
    result=vec4((saturation*(hue_color-1.0)+1.0)*ordered.x,scene.a);
}
