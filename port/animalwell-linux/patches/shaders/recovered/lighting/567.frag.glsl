#version 310 es
precision highp float;
precision highp int;
layout(std140,binding=0) uniform FrameConstants { vec4 frame[91]; };
layout(std140,binding=1) uniform TargetConstants { vec4 target_size; };
uniform highp sampler2D source_texture;
layout(location=2) in vec2 uv;
layout(location=0) out vec4 result;

float saturate_original(float value) { return isnan(value)?0.0:clamp(value,0.0,1.0); }
float minimum_original(float a,float b) {
    return isnan(b)?a:isnan(a)?b:min(a,b);
}
float field_distance(vec3 position) {
    vec2 radial=position.xy+-frame[85].zw;
    float radius=saturate_original(sqrt(dot(radial,radial))/frame[90].x);
    float distance=10000.0;
    float time=frame[87].x;
    for (int x=0;x<8;++x) {
        float column=float(x);
        float cell_x=column*42.0+-position.x;
        float cell_z=sin(column+time)*10.0+-50.0;
        for (int y=0;y<8;++y) {
            float row=float(y);
            vec3 cell=vec3(cell_x,
                sin(time*0.300000011920928955078125+float((x+y)*10))*20.0+row*21.0,
                cos(column*0.20000000298023223876953125+(row+time))*10.0+cell_z);
            vec3 local=vec3(21.0,-position.y,-position.z)+cell;
            float candidate=-radius*18.0+sqrt(dot(local,local));
            float blend=25.0-abs(-distance+candidate);
            blend=isnan(blend)?0.0:max(blend,0.0);
            distance=-(blend*blend)*0.00999999977648258209228515625+
                minimum_original(distance,candidate);
        }
    }
    return distance;
}
vec3 field_normal(vec3 position) {
    float baseline=field_distance(position);
    vec3 gradient=vec3(-baseline+field_distance(position+vec3(0.5,0.0,0.0)),
        -baseline+field_distance(position+vec3(0.0,0.5,0.0)),
        -baseline+field_distance(position+vec3(0.0,0.0,0.5)));
    float squared_length=dot(gradient,gradient);
    return 0.0<sqrt(squared_length)?inversesqrt(squared_length)*gradient:vec3(0.0,0.0,-1.0);
}
void main() {
    vec2 pixel=uv*target_size.xy;
    vec3 ray=vec3(-target_size.xy*0.5+pixel,900.0);
    ray=inversesqrt(dot(ray,ray))*ray;
    vec3 position=vec3(pixel,-100.0);
    float traveled=0.0;
    bool hit=false;
    for (int step=0;step<20;++step) {
        float distance=field_distance(position);
        if (distance<0.25) { hit=true; break; }
        traveled+=distance;
        position=ray*distance+position;
        if (350.0<traveled) break;
    }
    if (!hit) { result=texture(source_texture,uv); return; }
    vec3 normal=field_normal(position);
    vec3 sum=vec3(0.0);
    for (int i=0;i<16;++i) {
        vec3 toward=vec3(-position.xy+frame[46+i].xy,-position.z);
        float squared_distance=dot(toward,toward);
        toward=inversesqrt(squared_distance)*toward;
        float distance=sqrt(squared_distance);
        float range=saturate_original(distance/(frame[46+i].z*3.0));
        float range_squared=range*range;
        float attenuation=-range*(range_squared*range_squared)+1.0;
        float facing=dot(-toward,normal);
        vec3 reflection=normal*-(facing+facing)+-toward;
        float specular=exp2(log2(saturate_original(dot(reflection,-ray)))*50.0);
        float strength=i==0?attenuation*specular+0.25:attenuation*(specular+0.25);
        strength=floor(strength+strength)*0.5;
        vec3 contribution=(strength*frame[62+i].rgb)*2.0;
        if (0.0<frame[46+i].z) sum=contribution+sum;
    }
    result=vec4(sum,1.0);
}
