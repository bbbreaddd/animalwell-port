#version 310 es
precision highp float;
precision highp int;
layout(std140,binding=0) uniform FrameConstants {
    vec4 frame[88];
};
uniform vec2 aw_fragment_y,aw_fragment_scale;
uniform int aw_active_lights;
layout(location=2) in vec2 uv;
layout(location=1) in vec4 vertex_color;
layout(location=0) out vec4 result;
vec2 pixel_position() {
    return vec2(gl_FragCoord.x*aw_fragment_scale.x,aw_fragment_y.x+aw_fragment_y.y*gl_FragCoord.y*aw_fragment_scale.y);
}
float lamp() {
    vec3 light=frame[46].xyz;
    vec2 delta=pixel_position()-light.xy;
    float v=aw_active_lights>0 && light.z>0.0?max(1.0-dot(delta,delta)/max(light.z*light.z,1.0),0.0):0.0;
    return v*v;
}
vec3 glow(vec3 art) {
    float green=max(art.g-max(art.r,art.b),0.0);
    return vec3(0.08,0.25,0.12)*green;
}
void main() {
    vec2 pixel=pixel_position();
    float time=frame[87].x;
    float side_wave=(sin(-pixel.y*0.2+time*13.0+pixel.x*2.7)+
    sin(-pixel.y*0.3+time*23.0+pixel.x))*0.5+0.5;
    float left=side_wave*0.125;
    float right=left+0.875;
    if(uv.x<left || uv.x>right) discard;
    float top_wave=(sin(-time*10.0)+sin(-pixel.x*0.5+time*5.0))*0.5+0.5;
    float top=top_wave*0.125;
    if(uv.y<top) discard;
    float ripple=sin(pixel.y*0.25-time*3.0)*0.8+
    sin(-time*11.0+dot(pixel,vec2(2.1,0.0625)))+
    sin(-time*13.7+pixel.y*0.25+pixel.x*2.8)+sin(pixel.x);
    float edge=1.0-smoothstep(0.0,0.055,min(uv.x-left,right-uv.x));
    float crest=1.0-smoothstep(0.0,0.045,uv.y-top);
    float glint=smoothstep(1.55,2.35,-ripple);
    float highlight=max(max(edge*0.65,crest),glint*0.75);
    vec3 palette=frame[78].rgb;
    vec3 body=palette*vec3(0.30,0.40,0.72)+frame[81].rgb*0.02;
    vec3 sparkle=palette*vec3(0.65,0.8,1.1)+vec3(0.025,0.045,0.07)+lamp()*0.18;
    vec3 color=mix(body,sparkle,highlight)*vertex_color.rgb;
    float alpha=(0.065+highlight*0.285)*clamp(vertex_color.a,0.0,1.0);
    result=vec4(color,alpha);
}
