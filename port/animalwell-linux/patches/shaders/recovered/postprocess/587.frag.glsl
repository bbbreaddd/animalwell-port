#version 310 es
precision highp float;
precision highp int;
layout(std140,binding=1) uniform SceneDimensions { vec4 dimensions; };
uniform highp sampler2D scene_texture;
layout(location=2) in vec2 uv;
layout(location=0) out vec4 result;
float cubic(float value) { return (value*value)*(value*(-2.0)+3.0); }
float channel_at(vec2 source_uv,int component,float weight,bool square_horizontal) {
    vec2 pixel=source_uv*vec2(320.0,180.0);
    vec2 center=floor(pixel)+0.5;
    vec2 distance=abs(0.5-fract(pixel));
    vec2 doubled=distance+distance;
    vec2 curve=(distance*(-4.0)+3.0)*(doubled*doubled);
    vec2 center_uv=center*vec2(0.00312500004656612873077392578125,0.0055555556900799274444580078125);
    float horizontal=square_horizontal ? curve.x*curve.x : curve.x;
    vec2 filtered_uv=vec2(horizontal*((-center.x)*0.00312500004656612873077392578125+source_uv.x)+center_uv.x,center_uv.y);
    vec2 inverse_dimensions=vec2(1.0)/dimensions.xy;
    filtered_uv=clamp(filtered_uv,inverse_dimensions*0.5,(-inverse_dimensions)*0.5+1.0);
    float sample_value=texture(scene_texture,filtered_uv)[component];
    float saturated=clamp(sample_value,0.0,1.0);
    float row=clamp(1.0-((cubic(saturated)*weight)*(-curve.y)+curve.y),0.0,1.0);
    return exp2(log2(abs(cubic(row)*sample_value))*0.75);
}
void main() {
    float shift=(1.0/dimensions.x)*0.1500000059604644775390625;
    result.b=channel_at(uv+vec2(shift,0.0),2,0.800000011920928955078125,true);
    result.r=channel_at(uv-vec2(shift,0.0),0,0.60000002384185791015625,false);
    result.g=channel_at(uv,1,0.699999988079071044921875,true);
    result.a=1.0;
}
