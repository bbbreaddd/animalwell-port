#version 310 es
precision highp float;
precision highp int;
uniform highp sampler2D separated_lights;
layout(location=2) in vec2 uv;
layout(location=0) out vec4 result;
void main() {
    vec4 sum=vec4(0.0);
    for (int i=0;i<16;++i) {
        vec2 origin=vec2(float((i&3)*320),float((i>>2)*180));
        vec2 atlas_uv=(uv*vec2(320.0,180.0)+origin)*
            vec2(0.0007812500116415321826934814453125,0.001388888922519981861114501953125);
        sum+=texture(separated_lights,atlas_uv);
    }
    result=sum;
}
