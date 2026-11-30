#version 310 es
precision highp float;
precision highp int;
layout(std140,binding=0) uniform FrameConstants { vec4 frame[90]; };
uniform highp sampler2D source_texture;
uniform vec2 fragment_y;
layout(location=1) in vec4 vertex_color;
layout(location=2) in vec2 uv;
layout(location=0) out vec4 result;
vec3 mod289(vec3 value) {
    return -floor(value*0.00346020772121846675872802734375)*289.0+value;
}
vec3 permute(vec3 value) { return mod289(value*(value*34.0+1.0)); }
vec3 nonnegative(vec3 value) {
    return max(mix(value,vec3(0.0),isnan(value)),vec3(0.0));
}

// Original unscaled simplex contribution; the later UV warp supplies its scale.
float simplex_contribution(vec2 position) {
    const float skew=0.3660254180431365966796875;
    const float unskew=0.211324870586395263671875;
    vec2 cell=floor(position+dot(position,vec2(skew)));
    vec2 corner0=(position+-cell)+dot(cell,vec2(unskew));
    vec2 middle=corner0.y<corner0.x?vec2(1.0,0.0):vec2(0.0,1.0);
    vec4 corners=corner0.xyxy+vec4(unskew,unskew,-0.57735025882720947265625,-0.57735025882720947265625);
    corners.xy-=middle;
    cell=-floor(cell*0.00346020772121846675872802734375)*289.0+cell;
    vec3 gradients=permute(permute(cell.y+vec3(0.0,middle.y,1.0))+cell.x+vec3(0.0,middle.x,1.0));
    vec3 falloff=nonnegative(vec3(0.5)-vec3(dot(corner0,corner0),dot(corners.xy,corners.xy),dot(corners.zw,corners.zw)));
    falloff*=falloff;
    vec3 ramp=fract(gradients*0.024390242993831634521484375);
    vec3 gradient_x=ramp*2.0+-1.0;
    vec3 gradient_y=abs(gradient_x)+-0.5;
    gradient_x=-floor(ramp*2.0+-0.5)+gradient_x;
    vec3 normalization=-(gradient_x*gradient_x+gradient_y*gradient_y)*0.8537347316741943359375+1.792842864990234375;
    vec3 projection=vec3(gradient_x.x*corner0.x+corner0.y*gradient_y.x,
        gradient_x.yz*corners.xz+corners.yw*gradient_y.yz);
    return dot(falloff*falloff*normalization,projection);
}
float saturate_original(float value) { return isnan(value)?0.0:clamp(value,0.0,1.0); }
void main() {
    vec4 source=texture(source_texture,uv);
    if (all(equal(source.rgb,vec3(0.0,1.0,1.0)))) discard;
    vec2 pixel=vec2(gl_FragCoord.x,fragment_y.x+fragment_y.y*gl_FragCoord.y);
    float time=frame[87].x;
    vec2 position=pixel*0.0500000007450580596923828125;
    float noise1=simplex_contribution(vec2(time*1.5,0.0)+position);
    float noise2=simplex_contribution(vec2(0.0,time*0.4000000059604644775390625)+position);
    float field=saturate_original(((noise2*65.0+(noise1*65.0+0.5))+0.5)*0.5);
    float first_row=0.0>=((field+frame[89].w)+-1.0)?1.0:0.0;
    vec2 texel=vec2(1.0)/vec2(textureSize(source_texture,0));
    float palette_x=source.g*((-texel.x+(frame[83].z+frame[83].x))+-frame[83].x)+frame[83].x;
    palette_x=saturate_original(palette_x);
    vec2 palette_y=texel.yy*vec2(0.5,1.5)+frame[83].yy;
    vec3 second=texture(source_texture,clamp(vec2(palette_x,palette_y.y),0.0,1.0)).rgb;
    vec3 first=texture(source_texture,clamp(vec2(palette_x,palette_y.x),0.0,1.0)).rgb;
    result=vec4(first_row*(first+-second)+second,1.0)*vertex_color;
}
