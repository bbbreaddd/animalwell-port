#version 310 es
precision highp float;
precision highp int;

layout(std140,binding=0) uniform FrameConstants { vec4 frame[88]; };
layout(std140,binding=1) uniform TargetConstants { vec4 target_size; };
uniform highp sampler2D background_tiles, lighting_mask, visibility, foreground_lights, separated_lights;
uniform vec2 aw_fragment_y, aw_fragment_scale;
uniform int aw_active_lights;
layout(location=2) in vec2 uv;
layout(location=0) out vec4 result;

vec4 saturate_color(vec4 value) {
    return clamp(mix(value, vec4(0.0), isnan(value)), 0.0, 1.0);
}

void main() {
    vec2 pixel = vec2(gl_FragCoord.x * aw_fragment_scale.x,
        aw_fragment_y.x + aw_fragment_y.y * gl_FragCoord.y * aw_fragment_scale.y);
    vec2 screen_uv = pixel / target_size.xy;
    vec4 coverage = texture(visibility, screen_uv);
    if (coverage.z == 1.0 || coverage.w == 1.0) discard;
    mediump vec4 art = texture(background_tiles, uv);
    if (art.a == 0.0 || all(equal(art.rgb, vec3(0.0, 1.0, 1.0)))) discard;

    // Flat normals and direct atlas coordinates keep the authored light colors
    // without the original per-light normal and occlusion calculations.
    mediump vec3 light_sum = texture(lighting_mask, screen_uv).rgb;
    for (int i = 0; i < aw_active_lights; ++i) {
        vec3 light = frame[46 + i].xyz;
        vec2 delta = light.xy - pixel;
        if (light.z > 0.0 && dot(delta, delta) < light.z * light.z) {
            vec2 cell = vec2(float(i & 3), float(i >> 2));
            vec2 atlas_uv = (screen_uv + cell) * 0.25;
            mediump vec3 radiance = 0.875 * texture(separated_lights, atlas_uv).rgb;
            light_sum += radiance;
        }
    }

    mediump vec3 lighting = clamp(mix(light_sum, vec3(0.0), isnan(light_sum)), 0.0, 1.0);
    float unoccluded = 1.0 - max(coverage.z, coverage.w) >= 0.85 ? 1.0 : 0.0;
    mediump vec4 emitted = texture(foreground_lights, screen_uv - vec2(0.0, 0.05));
    float ambient_scale = mix(frame[86].z, 1.0, unoccluded) * frame[86].y;
    mediump vec4 ambient = ambient_scale * frame[78] * saturate_color(frame[79] + frame[80]);
    mediump vec3 shaded_ambient = ambient.rgb * (coverage.x >= 0.97 ? 1.0 : frame[86].z);
    mediump vec4 tint = mix(art, frame[81], frame[81].w);
    result = (vec4(unoccluded * emitted.rgb, emitted.a) +
              vec4(lighting + shaded_ambient, ambient.a + 1.0)) * tint;
}
