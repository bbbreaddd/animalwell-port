#version 310 es
precision highp float;
precision highp int;
layout(std140,binding=0) uniform SceneConstants { vec4 constants[82]; };
layout(std140,binding=1) uniform SceneDimensions { vec4 dimensions; };
uniform highp sampler2D scene_texture;
uniform highp sampler2D environment_texture;
layout(location=2) in vec2 uv;
layout(location=0) out vec4 result;
vec3 angle_sine, angle_cosine;

float saturate(float value) { return isnan(value) ? 0.0 : clamp(value,0.0,1.0); }
float torus_distance(vec3 position) {
    vec3 relative=constants[16].xyz-position;
    float rotated_z=angle_cosine.x*relative.z+angle_sine.x*(-relative.y);
    float rotated_y=angle_cosine.x*relative.y+angle_sine.x*relative.z;
    float rotated_x=angle_cosine.y*relative.x+angle_sine.y*rotated_z;
    float axial_z=angle_cosine.y*rotated_z+angle_sine.y*(-relative.x);
    vec2 radial=angle_cosine.zz*vec2(rotated_x,rotated_y)
               +angle_sine.zz*vec2(rotated_y,-rotated_x);
    vec2 ring=vec2(sqrt(dot(radial,radial))-constants[17].w,axial_z);
    return sqrt(dot(ring,ring))-constants[17].z;
}
vec3 surface_normal(vec3 position,float distance) {
    vec3 gradient=vec3(torus_distance(position+vec3(0.5,0.0,0.0))-distance,
                       torus_distance(position+vec3(0.0,0.5,0.0))-distance,
                       torus_distance(position+vec3(0.0,0.0,0.5))-distance);
    float squared=dot(gradient,gradient);
    return sqrt(squared)>0.0 ? inversesqrt(squared)*gradient : vec3(0.0,0.0,-1.0);
}
struct RayHit { vec3 position; vec3 direction; vec3 normal; float travel; bool hit; };
RayHit march(vec3 position,vec3 direction) {
    RayHit ray=RayHit(position,direction,vec3(0.0,0.0,-1.0),0.0,false);
    for (int step=0;step<20;++step) {
        float distance=torus_distance(ray.position);
        if (distance<0.25) {
            ray.hit=true;
            ray.normal=surface_normal(ray.position,distance);
            break;
        }
        ray.travel+=distance;
        ray.position=ray.direction*distance+ray.position;
        if (350.0<ray.travel) break;
    }
    return ray;
}
vec3 reflected(vec3 direction,vec3 normal) {
    float twice_dot=dot(direction,normal)+dot(direction,normal);
    return normal*(-twice_dot)+direction;
}
float edge_reflectance(RayHit ray) {
    return 1.0/inversesqrt(1.0-saturate(dot(ray.normal,-ray.direction)));
}
vec3 add_lights(vec3 color,RayHit ray) {
    for (int light=0;light<16;++light) {
        vec4 parameters=constants[46+light];
        if (!(parameters.z>0.0)) continue;
        vec3 delta=vec3(parameters.xy,0.0)-ray.position;
        float squared=dot(delta,delta);
        vec3 away=-(inversesqrt(squared)*delta);
        float distance=saturate(sqrt(squared)/(parameters.z*3.0));
        float distance_squared=distance*distance;
        float attenuation=(-distance)*(distance_squared*distance_squared)+1.0;
        float highlight=saturate(dot(reflected(away,ray.normal),-ray.direction));
        float brightness=attenuation*exp2(log2(highlight)*50.0)+0.25;
        float quantized=floor(brightness+brightness)*0.5;
        color=(quantized*constants[62+light].rgb)*2.0+color;
    }
    return color;
}
vec3 environment(vec3 direction,vec2 primary_position) {
    vec2 sample_uv=((primary_position/dimensions.xy)*2.0-1.0)*0.25
                  +(direction.xy*0.5+0.5)*0.75;
    vec3 scene=texture(environment_texture,clamp(sample_uv,0.0,1.0)).rgb;
    return constants[81].www*(-scene+constants[81].rgb)+scene;
}
void main() {
    vec3 angles=vec3(constants[16].w,constants[17].xy);
    angle_sine=sin(angles); angle_cosine=cos(angles);
    vec2 pixel=uv*dimensions.xy;
    vec3 direction=vec3((-dimensions.xy)*0.5+pixel,800.0);
    direction=inversesqrt(dot(direction,direction))*direction;
    RayHit primary=march(vec3(pixel,-200.0),direction);
    if (!primary.hit) { result=texture(scene_texture,uv); return; }
    vec3 color=add_lights(vec3(0.0),primary);
    vec3 reflection_direction=reflected(primary.direction,primary.normal);
    RayHit secondary=march(primary.normal*0.5+primary.position,reflection_direction);
    if (secondary.hit) {
        color=add_lights(color,secondary);
        color=environment(reflected(secondary.direction,secondary.normal),primary.position.xy)
              *edge_reflectance(secondary)+color;
    }
    color=environment(reflection_direction,primary.position.xy)*edge_reflectance(primary)+color;
    float depth_tint=(primary.position.z*constants[81].w)*0.0199999995529651641845703125;
    vec3 tint=(constants[78].rgb*constants[80].rgb)*constants[81].rgb;
    result=vec4(depth_tint*(tint-color)+color,1.0);
}
