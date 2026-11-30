#version 310 es
precision highp float;
precision highp int;
layout(location=2) in vec2 uv;
layout(location=0) out vec4 result;
uniform vec2 fragment_y;
vec2 pixel_position() { return vec2(gl_FragCoord.x,fragment_y.x+fragment_y.y*gl_FragCoord.y); }
float saturate_original(float value) { return clamp(isnan(value)?0.0:value,0.0,1.0); }
vec3 saturate_original(vec3 value) { return clamp(mix(value,vec3(0.0),isnan(value)),0.0,1.0); }
layout(std140,binding=0) uniform FrameConstants { vec4 frame[90]; };
layout(std140,binding=1) uniform TargetConstants { vec4 target_size; };
uniform highp sampler2D map_texture,map_overlay;
void main() {
    vec2 pixel=uv*target_size.xy;
    float scale=frame[88].w;
    float samples_per_axis=1.0/scale;
    vec2 offset=-(ceil(frame[84].zw*scale)/scale);
    vec2 center=target_size.xy*0.5+offset;
    float blink=sin(frame[87].x*5.0)*0.25+0.75;
    vec4 sum=vec4(0.0);
    for (int row=0;float(row)<samples_per_axis;++row) {
        for (int column=0;float(column)<samples_per_axis;++column) {
            vec2 sample_pixel=vec2(1.0-scale)+(center+((-center+(offset+(vec2(column,row)*scale+pixel)))/scale));
            vec2 coordinate=sample_pixel*vec2(0.00124999997206032276153564453125,0.00189393945038318634033203125);
            vec4 map=texture(map_texture,coordinate);
            int flags=int(map.a*255.0);
            vec3 visible=(flags&1)!=0?(map.rgb+texture(map_overlay,coordinate).rgb)*0.949999988079071044921875:vec3(0.0);
            float selected=(flags&240)!=0?blink:0.0;
            sum+=vec4(vec3(selected)+visible,0.949999988079071044921875);
        }
    }
    if (pixel.y>=target_size.y-24.0 || pixel.y<10.0 || pixel.x>=-frame[89].y+target_size.x || pixel.x<frame[89].x)
        result=vec4(0.0);
    else result=sum/(samples_per_axis*samples_per_axis);
}
