#version 310 es
precision highp float;
precision highp int;
layout(std140,binding=0) uniform SceneConstants { vec4 constants[88]; };
uniform highp sampler2D scene_texture;
layout(location=2) in vec2 uv;
layout(location=0) out vec4 result;
void main() {
    vec2 controls=constants[87].xy;
    vec2 phase=controls*vec2(3.1415927410125732421875,15.7079639434814453125);
    phase.x=uv.y*10.0+phase.x;
    vec2 wave=sin(phase);
    float radial_phase=(wave.y*0.5+0.5)*2.0-1.0;
    float strength_squared=controls.y*controls.y;
    vec2 centered=vec2(wave.x*strength_squared+uv.x,uv.y)-0.5;
    float spin=clamp(controls.y-0.1500000059604644775390625,0.0,1.0);
    float angle=((spin*spin)*spin)*62.83185577392578125;
    float sine=sin(angle), cosine=cos(angle);
    vec2 rotated=vec2(dot(vec2(cosine,-sine),centered),dot(vec2(sine,cosine),centered));
    vec2 warped=(-(vec2(radial_phase)*(inversesqrt(dot(rotated,rotated))*rotated)))
                 *(strength_squared*5.0)+(rotated+0.5);
    vec2 cell=floor(warped+16.0);
    bvec2 positive=greaterThanEqual(cell*2.0,-cell*2.0);
    vec2 parity_scale=mix(vec2(-2.0),vec2(2.0),positive);
    vec2 parity_half=mix(vec2(-0.5),vec2(0.5),positive);
    vec2 fraction=fract(warped);
    vec2 folded_uv=trunc(fract(cell*parity_half)*parity_scale)*(fraction*(-2.0)+1.0)+fraction;
    vec4 scene=texture(scene_texture,folded_uv);
    float darkness=exp2(log2(abs(controls.y))*15.0);
    scene=darkness*(-scene)+scene;
    float blend=clamp(controls.y-0.100000001490116119384765625,0.0,1.0);
    result=blend*(-scene+vec4(0.0,0.0,scene.b,1.0))+scene;
}
