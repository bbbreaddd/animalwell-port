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
uniform highp sampler2D visibility;
void main() {
    uvec2 cell=uvec2(uv*target_size.xy);
    float phase=(frame[87].x*0.100000001490116119384765625+float(cell.x)*target_size.x)+pixel_position().y;
    float horizontal=(cos(phase*0.114000000059604644775390625+3.7000000476837158203125)+(sin(phase*-3.9001562595367431640625)+sin(phase)))*0.0024999999441206455230712890625;
    float checker=float(int(((cell.y&1u)==0u?1u:0u)^((cell.x&1u)==0u?1u:0u)));
    vec2 hash_cell=vec2(uvec2(ivec2(cell)*100));
    float vertical=(fract(sin(dot(hash_cell,vec2(12.98980045318603515625,78.233001708984375)))*43758.546875)*2.0-1.0)*0.004999999888241291046142578125;
    float cover=texture(visibility,uv+vec2(horizontal,vertical)).r;
    float band=cover<=0.20999999344348907470703125?0.0:cover<=0.25?checker*frame[86].z:cover<=0.300000011920928955078125?frame[86].z:cover<=0.3950000107288360595703125?checker*(1.0-frame[86].z)+frame[86].z:1.0;
    float strength=min((-band+cover)*0.4000000059604644775390625+band,band);
    vec3 blue=saturate_original(strength*vec3(0.0,0.0,0.5));
    result=strength*(vec4(1.0)-vec4(blue.g,blue.g,blue.b,1.0))+vec4(blue,1.0);
}
