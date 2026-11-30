#version 310 es
precision highp float;
precision highp int;
layout(std140,binding=0) uniform FrameConstants { vec4 frame[88]; };
layout(std140,binding=1) uniform TargetConstants { vec4 target_size; };
layout(location=2) in vec2 uv;
layout(location=0) out vec4 result;
uniform highp sampler2D source_texture;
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
void main() {
    vec2 pixel=uv*target_size.xy;
    float time=frame[87].x;
    vec2 noise=vec2(simplex_contribution(pixel+vec2(time*0.5,0.0)),
        simplex_contribution((pixel*0.5+vec2(time,1000.0))+vec2(1000.0,time*0.20000000298023223876953125)));
    vec2 warped_uv=(-noise*325.0+pixel)/target_size.xy;
    result=vec4(texture(source_texture,warped_uv).rgb,1.0);
}
