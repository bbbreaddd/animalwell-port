#version 310 es
precision highp float;
precision highp int;
layout(std140,binding=0) uniform FrameConstants { vec4 frame[88]; };
layout(std140,binding=1) uniform TargetConstants { vec4 target_size; };
uniform highp sampler2D background_tiles;
uniform highp sampler2D background_normals;
uniform highp sampler2D visibility;
uniform highp sampler2D lighting_mask;
uniform highp sampler2D foreground_lights;
uniform highp sampler2D separated_lights;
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
vec4 saturate_original(vec4 value) {
    return clamp(mix(value,vec4(0.0),isnan(value)),0.0,1.0);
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
float light_wave(float phase) {
    return cos(phase*0.114000000059604644775390625+3.7000000476837158203125)+
        (sin(phase)+sin(phase*-3.9001562595367431640625));
}
void main() {
    vec2 pixel=vec2(gl_FragCoord.x,fragment_y.x+fragment_y.y*gl_FragCoord.y);
    vec2 screen_uv=pixel/target_size.xy;
    vec4 first_coverage=texture(visibility,screen_uv);
    if (first_coverage.z==1.0 || first_coverage.w==1.0) discard;
    vec4 color=texture(background_tiles,uv);
    if (color.a==0.0 || all(equal(color.rgb,vec3(0.0,1.0,1.0)))) discard;
    float time=frame[87].x;
    vec2 noise=vec2(simplex_contribution(vec2(time*0.5,0.0)+pixel),
        simplex_contribution((pixel*0.5+vec2(time,1000.0))+vec2(1000.0,time*0.20000000298023223876953125)));
    float jitter_phase=(time*0.100000001490116119384765625+pixel.x*target_size.x)+pixel.y;
    vec2 jitter=vec2(light_wave(jitter_phase),
        fract(sin(dot(pixel*100.0,vec2(12.98980045318603515625,78.233001708984375)))*43758.546875)*2.0+-1.0);
    vec2 coverage_uv=(pixel+vec2(-1.5,-0.5))/target_size.xy;
    float shifted_visibility=texture(visibility,jitter*vec2(0.0024999999441206455230712890625,0.004999999888241291046142578125)+coverage_uv).x;
    vec4 shifted_coverage=texture(visibility,jitter*vec2(0.000750000006519258022308349609375,0.00150000001303851604461669921875)+coverage_uv);
    vec3 raw_normal=texture(background_normals,screen_uv).rgb*2.0+-1.0;
    float inverse_length=inversesqrt(dot(raw_normal,raw_normal));
    vec3 normal=inverse_length*raw_normal;
    float normal_factor=(-raw_normal.z*inverse_length+1.0)*0.5+normal.z;
    vec2 noise_uv=noise*0.64999997615814208984375+screen_uv;
    vec3 light_sum=normal_factor*texture(lighting_mask,noise_uv).rgb;
    vec4 emitted_light=texture(foreground_lights,screen_uv+vec2(0.0,-0.0500000007450580596923828125));
    float phase=(pixel.x*target_size.x+time)+pixel.y;
    float wave=light_wave(phase);
    for (int i=0;i<16;++i) {
        vec3 light=frame[46+i].xyz;
        if (0.0<light.z) {
            vec2 delta=-pixel+light.xy;
            if (sqrt(dot(delta,delta))<light.z) {
                vec3 toward=vec3(delta,32.0);
                toward=inversesqrt(dot(toward,toward))*toward;
                float lambert=dot(vec3(toward.x,-toward.y,toward.z),normal);
                lambert=isnan(lambert)?0.0:clamp(lambert,0.0,1.0);
                float band_input=(wave*0.00999999977648258209228515625+lambert)+0.25;
                float band=(floor(band_input+band_input)*0.5+-1.0)*0.5+1.0;
                vec2 cell=vec2(float((i&3)*320),float((i>>2)*180));
                vec2 atlas_uv=(((delta/target_size.xy*0.0500000007450580596923828125+noise_uv)*vec2(320.0,180.0)+cell)*vec2(0.0007812500116415321826934814453125,0.001388888922519981861114501953125));
                vec2 occlusion_uv=(noise*130.0+(-delta*0.800000011920928955078125+light.xy))/target_size.xy;
                vec3 radiance=band*texture(separated_lights,atlas_uv).rgb;
                float unblocked=1.25-texture(visibility,occlusion_uv).w;
                float occlusion=floor(unblocked+unblocked)*0.5;
                light_sum=radiance*occlusion+light_sum;
            }
        }
    }
    vec3 clamped_light=min(nonnegative(light_sum),vec3(1.0));
    float coverage_max=isnan(shifted_coverage.z)?shifted_coverage.w:
        isnan(shifted_coverage.w)?shifted_coverage.z:max(shifted_coverage.w,shifted_coverage.z);
    float unoccluded=1.0-coverage_max>=0.85000002384185791015625?1.0:0.0;
    float ambient_band_input=(wave*0.00999999977648258209228515625+dot(vec2(0.60000002384185791015625,0.800000011920928955078125),normal.yz))+0.25;
    float ambient_band=floor(ambient_band_input+ambient_band_input)*0.5;
    float ambient_scale=unoccluded*(-frame[86].y*frame[86].z+frame[86].y)+frame[86].z*frame[86].y;
    vec4 ambient_color=ambient_scale*frame[78];
    vec4 ambient_response=saturate_original(frame[79]*ambient_band+frame[80]);
    vec4 ambient=ambient_color*ambient_response;
    float visible=shifted_visibility>=0.9700000286102294921875?1.0:0.0;
    vec3 shaded_ambient=ambient.rgb*frame[86].zzz;
    shaded_ambient=visible*(ambient_color.rgb*ambient_response.rgb+-shaded_ambient)+shaded_ambient;
    vec4 tint=frame[81].wwww*(-color+frame[81])+color;
    result=((vec4(unoccluded*emitted_light.rgb,emitted_light.a)*normal_factor+
        vec4(clamped_light,ambient.a))+vec4(shaded_ambient,1.0))*tint;
}
