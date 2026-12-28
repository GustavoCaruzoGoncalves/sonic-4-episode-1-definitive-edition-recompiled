#version 450
layout(set=0, binding=0) uniform sampler2D t;
layout(push_constant) uniform P { vec4 scale_offset; vec4 depth_lod; } p;
layout(location=0) in vec2 uv; layout(location=1) in vec4 color; layout(location=0) out vec4 o;
void main() { o = (p.depth_lod.y < 0 ? texture(t, uv) : textureLod(t, uv, p.depth_lod.y)) * color; }
