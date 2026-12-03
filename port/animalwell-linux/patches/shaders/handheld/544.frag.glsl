#version 310 es
precision highp float;
precision highp int;
layout(binding=0,std140) uniform aw_ps_0 { vec4 frame[88]; };
layout(binding=1,std140) uniform aw_ps_1 { vec4 target_size; };
uniform highp sampler2D background_texture;
layout(location=2) in vec2 uv;
layout(location=0) out vec4 result;
void main() {
 vec2 pixel=uv*target_size.xy;
 vec3 ray=normalize(vec3(pixel-target_size.xy*0.5,900.0));
 vec2 env_uv=clamp(uv*0.5+ray.xy*0.375+0.125,0.0,1.0);
 vec3 environment=texture(background_texture,env_uv).rgb;
 float fresnel=sqrt(1.0-ray.z);
 vec3 lights=vec3(0.0);
 for(int i=0;i<floatBitsToInt(frame[87].w);++i) {
  vec2 delta=frame[46+i].xy-pixel;
  float distance=sqrt(dot(delta,delta)+10000.0);
  float highlight=clamp(dot(vec3(delta,-100.0)/distance,ray),0.0,1.0);
  float attenuation=min(distance/max(frame[46+i].z,48.0)/3.0,1.0);
  float a2=attenuation*attenuation;
  float strength=(1.0-attenuation*a2*a2)*pow(highlight,50.0);
  lights+=floor(2.0*(strength+0.25))*frame[62+i].rgb;
 }
 vec3 color=mix(environment,frame[81].rgb,frame[81].w)*fresnel+lights;
 color-=frame[81].w*(frame[78].rgb*frame[80].rgb*frame[81].rgb-color);
 result=vec4(color,0.0);
}
