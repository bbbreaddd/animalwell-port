#version 310 es
precision highp float;
precision highp int;
layout(std140,binding=0) uniform FrameConstants { vec4 frame[88]; };
layout(std140,binding=1) uniform TargetConstants { vec4 target_size; };
uniform highp sampler2D source_texture;
layout(location=2) in vec2 uv;
layout(location=0) out vec4 result;

float minimum_original(float a,float b) { return isnan(a)?b:(isnan(b)?a:min(a,b)); }
float maximum_original(float a,float b) { return isnan(a)?b:(isnan(b)?a:max(a,b)); }
float saturate_original(float value) { return minimum_original(maximum_original(value,0.0),1.0); }
float smooth_union(float a,float b) {
    float overlap=maximum_original(20.0-abs(-a+b),0.0);
    return (-(overlap*overlap))*0.012500000186264514923095703125+minimum_original(a,b);
}
float scene_distance_strict(vec3 point) {
    float distance=10000.0;
    for(int cylinder=0;cylinder<7;++cylinder) {
        vec3 relative=vec3(float(cylinder)*54.0,0.0,100.0)-point;
        float radial=sqrt(dot(relative.xz,relative.xz))+-15.0;
        float vertical=abs(relative.y)+-180.0;
        distance=smooth_union(distance,maximum_original(radial,vertical));
    }
    for(int sphere=24;sphere<45;++sphere) {
        vec3 relative=-point+frame[sphere].xyz;
        distance=smooth_union(distance,sqrt(dot(relative,relative))+-frame[sphere].w);
    }
    return distance;
}
#ifdef AW_FINITE_FIELD
float smooth_union_finite(float a,float b) {
    float overlap=max(20.0-abs(-a+b),0.0);
    return (-(overlap*overlap))*0.012500000186264514923095703125+min(a,b);
}
float scene_distance_finite(vec3 point) {
    float distance=10000.0;
    for(int cylinder=0;cylinder<7;++cylinder) {
        vec3 relative=vec3(float(cylinder)*54.0,0.0,100.0)-point;
        float radial=sqrt(dot(relative.xz,relative.xz))+-15.0;
        float vertical=abs(relative.y)+-180.0;
        distance=smooth_union_finite(distance,max(radial,vertical));
    }
    for(int sphere=24;sphere<45;++sphere) {
        vec3 relative=-point+frame[sphere].xyz;
        distance=smooth_union_finite(distance,sqrt(dot(relative,relative))+-frame[sphere].w);
    }
    return distance;
}
#endif
float scene_distance(vec3 point) {
#ifdef AW_FINITE_FIELD
    return scene_distance_finite(point);
#else
    return scene_distance_strict(point);
#endif
}
void main() {
    vec4 reflection_tint=frame[81];
    vec3 depth_tint=frame[78].xyz*frame[80].xyz;
    vec2 pixel=uv*target_size.xy;
    vec3 view=vec3((-target_size.xy)*0.5+pixel,900.0);
    vec3 direction=inversesqrt(dot(view,view))*view;
    vec3 point=vec3(pixel,-100.0);
    vec3 normal=vec3(0.0,0.0,-1.0);
    float traveled=0.0;
    float alpha=0.0;
    for(int step=0;step<20;++step) {
        float distance=scene_distance(point);
        if(distance<0.25) {
            vec3 gradient=vec3(scene_distance(point+vec3(0.5,0.0,0.0)),
                scene_distance(point+vec3(0.0,0.5,0.0)),scene_distance(point+vec3(0.0,0.0,0.5)));
            gradient=-vec3(distance)+gradient;
            float length_squared=dot(gradient,gradient);
            normal=0.0<sqrt(length_squared)?inversesqrt(length_squared)*gradient:vec3(0.0,0.0,-1.0);
            alpha=1.0;
            break;
        }
        traveled+=distance;
        point=direction*distance+point;
        if(350.0<traveled) break;
    }
    float facing=saturate_original(dot(normal,-direction));
    float rim=1.0/inversesqrt(1.0-facing);
    vec3 light_sum=vec3(0.0);
    int count=floatBitsToInt(frame[87].w);
    for(int light=0;light<count;++light) {
        vec3 toward=vec3(-point.xy+frame[46+light].xy,-point.z);
        float length_squared=dot(toward,toward);
        float inverse_length=inversesqrt(length_squared);
        float falloff=sqrt(length_squared)/(maximum_original(48.0,frame[46+light].z)*3.0);
        falloff=minimum_original(falloff,1.0);
        float squared=falloff*falloff;
        vec3 incoming=-(inverse_length*toward);
        float normal_dot=dot(incoming,normal);
        vec3 reflection=normal*(-(normal_dot+normal_dot))+incoming;
        float highlight=saturate_original(dot(reflection,-direction));
        float specular=((-falloff)*(squared*squared)+1.0)*exp2(log2(highlight)*50.0)+0.25;
        float band=floor(specular+specular)*0.5;
        light_sum=(band*frame[62+light].xyz)*2.0+light_sum;
    }
    float twice_dot=dot(direction,normal)*2.0;
    vec2 reflection_uv=((point.xy/target_size.xy)*2.0+vec2(-1.0))*0.25+
        ((normal.xy*(-twice_dot)+direction.xy)*0.5+vec2(0.5))*0.75;
    reflection_uv=vec2(saturate_original(reflection_uv.x),saturate_original(reflection_uv.y));
    vec3 reflected=texture(source_texture,reflection_uv).rgb;
    vec3 color=(reflection_tint.www*(-reflected+reflection_tint.xyz)+reflected)*rim+light_sum;
    float depth=(point.z*reflection_tint.w)*0.00999999977648258209228515625;
    color=depth*(depth_tint*reflection_tint.xyz+-color)+color;
    result=vec4(color,alpha);
}
