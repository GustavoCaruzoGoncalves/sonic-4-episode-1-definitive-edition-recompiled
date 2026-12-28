#version 450
layout(location=0) in vec3 pos; layout(location=1) in vec2 uv; layout(location=2) in vec4 color;
layout(push_constant) uniform P { vec4 scale_offset; vec4 depth_lod; } p;
layout(location=0) out vec2 o_uv; layout(location=1) out vec4 o_color;
void main() { gl_Position = vec4(pos.xy * p.scale_offset.xy + p.scale_offset.zw, pos.z + p.depth_lod.x, 1); o_uv = uv; o_color = color; }
