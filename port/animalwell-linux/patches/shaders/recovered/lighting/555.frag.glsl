#version 310 es
precision highp float;
precision highp int;
layout(std140,binding=0) uniform FrameConstants { vec4 frame[88]; };
layout(std140,binding=1) uniform TargetConstants { vec4 target_size; };
uniform highp sampler2D source_texture;
uniform highp sampler2D foreground_lights;
uniform highp sampler2D separated_lights;
uniform highp sampler2D visibility;
uniform vec2 fragment_y;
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
void main() {
    vec4 source=texture(source_texture,uv);
    vec3 tinted=frame[81].www*(-source.rgb+frame[81].rgb)+source.rgb;
    vec3 sum=tinted*((texture(foreground_lights,uv).rgb*frame[86].www)*0.25+frame[78].rgb);
    vec2 pixel=vec2(gl_FragCoord.x,fragment_y.x+fragment_y.y*gl_FragCoord.y);
    float time=frame[87].x;
    vec2 noise=vec2(simplex_contribution(vec2(time*0.5,0.0)+pixel),
        simplex_contribution((pixel*0.5+vec2(time,1000.0))+vec2(1000.0,time*0.20000000298023223876953125)));
    vec2 noise_uv=noise*0.64999997615814208984375+uv;
    vec3 light_color=tinted*frame[86].www;
    for (int i=0;i<16;++i) {
        vec3 light=frame[46+i].xyz;
        if (0.0<light.z) {
            vec2 delta=-pixel+light.xy;
            if (sqrt(dot(delta,delta))<light.z) {
                vec2 occlusion_uv=(noise*130.0+(-delta*0.64999997615814208984375+light.xy))/target_size.xy;
                vec2 unblocked=vec2(1.0)-texture(visibility,occlusion_uv).yw;
                float gate=unblocked.y*unblocked.x>=0.699999988079071044921875?1.0:0.0;
                vec2 cell=vec2(float((i&3)*320),float((i>>2)*180));
                vec2 atlas_uv=(((delta/target_size.xy*0.0500000007450580596923828125+noise_uv)*vec2(320.0,180.0)+cell)*
                    vec2(0.0007812500116415321826934814453125,0.001388888922519981861114501953125));
                sum=(light_color*texture(separated_lights,atlas_uv).rgb)*gate+sum;
            }
        }
    }
    result=vec4(sum,source.a);
}
