#version 310 es
precision highp float;
precision highp int;
layout(std140,binding=0) uniform FrameConstants { vec4 frame[88]; };
uniform vec2 aw_fragment_y, aw_fragment_scale;
uniform highp sampler2D sprite_texture, lighting_mask, visibility, foreground_lights;
layout(location=2) in vec2 uv;
layout(location=1) in vec4 vertex_color;
layout(location=0) out vec4 result;

void main() {
    vec4 art = texture(sprite_texture, uv);
    if (all(equal(art.rgb, vec3(0.0, 1.0, 1.0)))) discard;
    vec2 pixel = vec2(gl_FragCoord.x * aw_fragment_scale.x,
        aw_fragment_y.x + aw_fragment_y.y * gl_FragCoord.y * aw_fragment_scale.y);
    vec2 screen_uv = pixel * vec2(1.0 / 320.0, 1.0 / 180.0);
    vec4 cover = texture(visibility, screen_uv);
    float visibility_scale = (-cover.a + cover.b) * 0.5 + cover.a >= 0.40939998626708984375 ||
        0.375 >= cover.r ? 0.5 : 1.0;
    vec3 ambient = (frame[78].rgb * ((frame[80].rgb - frame[79].rgb) * 0.5 +
        frame[79].rgb) - frame[78].rgb) * 0.25 + frame[78].rgb;
    vec3 light = visibility_scale * (texture(lighting_mask, screen_uv).rgb + ambient) +
        texture(foreground_lights, screen_uv).rgb;
    light = clamp(mix(light, vec3(0.0), isnan(light)), 0.0, 1.5);
    vec4 tinted = art * vertex_color;
    result = vec4(tinted.rgb * light, tinted.a);
}
