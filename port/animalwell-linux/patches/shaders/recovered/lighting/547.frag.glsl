#version 310 es
precision highp float;
precision highp int;
layout(std140,binding=0) uniform TargetConstants { vec4 target_size; };
uniform highp sampler2D source_texture;
layout(location=2) in vec2 uv;
layout(location=0) out vec4 result;
vec4 maximum_original(vec4 a,vec4 b) {
    return mix(mix(max(a,b),b,isnan(a)),a,isnan(b));
}
void accumulate_tap(vec2 offset,vec2 step_uv,float weight,
                    inout vec4 maximum,inout float occupancy) {
    vec4 sample_color=texture(source_texture,offset*step_uv+uv);
    if (any(notEqual(sample_color.rgb,vec3(0.0)))) {
        maximum=maximum_original(maximum,sample_color);
        occupancy=weight+occupancy;
    }
}
void accumulate_row(float y,vec2 step_uv,vec4 weights,float last_weight,
                    inout vec4 maximum,inout float occupancy) {
    accumulate_tap(vec2(-2.0,y),step_uv,weights.x,maximum,occupancy);
    accumulate_tap(vec2(-1.0,y),step_uv,weights.y,maximum,occupancy);
    accumulate_tap(vec2( 0.0,y),step_uv,weights.z,maximum,occupancy);
    accumulate_tap(vec2( 1.0,y),step_uv,weights.w,maximum,occupancy);
    accumulate_tap(vec2( 2.0,y),step_uv,last_weight,maximum,occupancy);
}
void main() {
    vec2 pixel=uv*target_size.xy;
    float phase=pixel.x*231.0+pixel.y;
    float wave=(cos(phase*1.11399996280670166015625+3.7000000476837158203125)+
        (sin(phase*3.9001562595367431640625)+sin(phase)))*0.5;
    vec2 step_uv=vec2(wave)/target_size.xy;
    vec4 maximum=vec4(0.0);
    float occupancy=0.0;
    accumulate_row(-2.0,step_uv,vec4(1.0,2.0,3.0,2.0),1.0,maximum,occupancy);
    accumulate_row(-1.0,step_uv,vec4(2.0,3.0,4.0,3.0),2.0,maximum,occupancy);
    accumulate_row( 0.0,step_uv,vec4(3.0,4.0,5.0,4.0),3.0,maximum,occupancy);
    accumulate_row( 1.0,step_uv,vec4(2.0,3.0,4.0,3.0),2.0,maximum,occupancy);
    accumulate_row( 2.0,step_uv,vec4(1.0,2.0,3.0,3.0),1.0,maximum,occupancy);
    result=4.0<occupancy?maximum:vec4(0.0,0.0,0.0,1.0);
}
