#version 310 es
precision highp float;
precision highp int;
layout(std140,binding=0) uniform FrameConstants { vec4 frame[88]; };
uniform vec2 fragment_y;
layout(location=2) in vec2 uv;
layout(location=0) out vec4 result;
float hash_cell(vec2 cell) {
    return fract(sin(dot(cell,vec2(12.98980045318603515625,78.233001708984375)))*43758.546875);
}
float value_noise(vec2 position) {
    vec2 cell=floor(position);
    float a=hash_cell(cell), b=hash_cell(cell+vec2(1.0,0.0));
    float c=hash_cell(cell+vec2(0.0,1.0)), d=hash_cell(cell+vec2(1.0));
    vec2 local=fract(position), squared=local*local;
    vec2 slope=-local*2.0+3.0;
    vec2 blend=slope*squared;
    return (blend.x*(-b+d))*blend.y+
        ((blend.y*(-a+c))*(-squared.x*slope.x+1.0)+(blend.x*(-a+b)+a));
}
float fractal_noise(vec2 position) {
    float value=0.0, weight=0.5;
    for (int octave=0;octave<5;++octave) {
        value=weight*value_noise(position)+value;
        vec2 rotated=vec2(dot(position,vec2(0.877582550048828125,-0.47942554950714111328125)),
                          dot(position,vec2(0.47942554950714111328125,0.877582550048828125)));
        position=rotated*2.0+100.0;
        weight*=0.5;
    }
    return value;
}
float warped_noise(vec2 position,out vec2 first_warp,out vec2 second_warp) {
    first_warp=vec2(fractal_noise(position),fractal_noise(position+1.0));
    second_warp=vec2(fractal_noise(frame[87].xx*vec2(-0.2700000107288360595703125,0.920000016689300537109375)+((position+first_warp)+vec2(0.699999988079071044921875,9.19999980926513671875))),
        fractal_noise(frame[87].xx*vec2(0.1500000059604644775390625,0.4199999868869781494140625)+((position+first_warp)+vec2(0.12999999523162841796875,2.7999999523162841796875))));
    return fractal_noise(position+second_warp);
}
float height_at(vec2 coordinate) {
    vec2 first_warp, second_warp;
    return warped_noise(coordinate*15.0,first_warp,second_warp);
}
float saturate_original(float value) { return clamp(isnan(value)?0.0:value,0.0,1.0); }
void main() {
    vec2 first_warp,second_warp;
    float value=warped_noise(uv*26.6666660308837890625,first_warp,second_warp);
    float palette_band=min((value*value)*4.0,1.0);
    vec3 palette=palette_band*(frame[79].rgb-frame[80].rgb)+frame[80].rgb;
    palette=min(sqrt(dot(first_warp,first_warp)),1.0)*(-palette+frame[78].rgb)+palette;
    palette=min(abs(second_warp.x),1.0)*(vec3(0.666666686534881591796875,1.0,1.0)-palette)+palette;
    vec2 coordinate=uv*1.77777779102325439453125;
    float dx=height_at(coordinate+vec2(0.5,0.0))-height_at(coordinate+vec2(-0.5,-0.0));
    float dy=height_at(coordinate+vec2(0.0,0.5))-height_at(coordinate+vec2(-0.0,-0.5));
    vec3 normal=vec3(dx,dy,-dy+(1.0-dx));
    normal=inversesqrt(dot(normal,normal))*normal;
    vec3 bands=(floor((palette+0.100000001490116119384765625)*5.0)*frame[80].rgb)*0.20000000298023223876953125;
    vec2 pixel=vec2(gl_FragCoord.x,fragment_y.x+fragment_y.y*gl_FragCoord.y);
    vec3 lighting=vec3(0.0);
    for (int i=0;i<8;++i) {
        vec3 light=frame[46+i].xyz;
        vec3 delta=vec3(-pixel+light.xy,-20.0);
        float distance_squared=dot(delta,delta);
        float attenuation=saturate_original(sqrt(distance_squared)/(2.5*light.z));
        float response=saturate_original(dot(-(inversesqrt(distance_squared)*delta),normal));
        float strength=floor((( -attenuation*(attenuation*attenuation)+1.0)*response+0.0625)*8.0)*0.125;
        if (0.0<light.z) lighting=(strength*bands)*frame[62+i].rgb+lighting;
    }
    float alpha=floor((exp2(log2(min(abs(normal.z),1.0))*10.0)+0.0500000007450580596923828125)*10.0)*0.100000001490116119384765625;
    result=vec4(lighting,alpha);
}
