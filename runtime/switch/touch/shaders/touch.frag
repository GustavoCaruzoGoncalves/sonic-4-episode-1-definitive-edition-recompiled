#version 450
layout(push_constant) uniform P { vec4 rect, uv, color; } p;
layout(set = 0, binding = 0) uniform mediump sampler2D picture;    /* grey times alpha, alpha */
layout(location = 0) in vec2 at;
layout(location = 0) out mediump vec4 color;
void main() { const mediump vec2 t = texture(picture, at).rg; color = vec4(p.color.rgb * t.r, t.g) * p.color.a; }
