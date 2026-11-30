#version 310 es
precision highp float;
precision highp int;
uniform highp sampler2D background_tiles;
uniform highp sampler2D foreground;
uniform highp sampler2D midground;
layout(location=2) in vec2 uv;
layout(location=0) out vec4 visibility;
void main() {
    visibility=vec4(1.0,texture(background_tiles,uv).a,
                   texture(foreground,uv).a,texture(midground,uv).a);
}
