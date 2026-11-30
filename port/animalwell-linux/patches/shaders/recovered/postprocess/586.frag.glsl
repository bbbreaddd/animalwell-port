#version 310 es
precision highp float;
precision highp int;
layout(std140,binding=0) uniform SceneConstants { vec4 constants[89]; };
layout(std140,binding=1) uniform SceneDimensions { vec4 dimensions; };
uniform highp sampler2D scene_texture;
layout(location=2) in vec2 uv;
layout(location=0) out vec4 result;
void main() {
    float pixel_y=uv.y*dimensions.y, waterline=constants[88].z;
    bool reflected=waterline<pixel_y;
    float fade=1.0-clamp((pixel_y-waterline)*0.01666666753590106964111328125,0.0,1.0);
    float amplitude=(waterline-pixel_y)*0.00039999998989515006542205810546875;
    float reflected_y=(waterline*2.0-pixel_y)/dimensions.y;
    vec2 reflected_uv=vec2(amplitude*sin(uv.x*63.0+(reflected_y*200.0+constants[87].x))+uv.x,reflected_y);
    result=texture(scene_texture,reflected ? reflected_uv : uv);
    if (reflected) result.rgb=(vec3(fade)*result.rgb)*vec3(0.5,0.5,0.699999988079071044921875);
}
