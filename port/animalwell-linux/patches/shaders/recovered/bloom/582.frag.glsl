#version 310 es
precision highp float;
uniform highp sampler2D source_texture;
layout(location=2) in vec2 uv;
layout(location=0) out vec4 result;
void main() {
    vec3 color=texture(source_texture,uv).rgb;
    float luminance=dot(color,vec3(0.2125999927520751953125,0.715200006961822509765625,0.072200000286102294921875));
    result=vec4(luminance>0.0 ? color*luminance*0.5 : vec3(0.0),1.0);
}
