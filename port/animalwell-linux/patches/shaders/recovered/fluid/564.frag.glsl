#version 310 es
precision highp float;
precision highp int;
uniform highp sampler2D dye_texture;
uniform vec2 fragment_y;
layout(location=2) in vec2 uv;
layout(location=0) out vec4 result;
void main() {
    vec4 dye=texture(dye_texture,uv);
    result.rgb=floor((dye.rgb+vec3(0.125))*8.0)*0.125;
    uint alpha=dye.a<0.20000000298023223876953125 ? 0u : uint((dye.a+0.0555555559694766998291015625)*9.0);
    if ((alpha&1u)!=0u && alpha<4u) {
        uint x=uint(gl_FragCoord.x);
        uint y=uint(fragment_y.x+fragment_y.y*gl_FragCoord.y);
        alpha=((x&1u)==(y&1u)) ? alpha-1u : min(alpha+1u,9u);
    }
    result.a=float(alpha)*0.111111111938953399658203125;
}
