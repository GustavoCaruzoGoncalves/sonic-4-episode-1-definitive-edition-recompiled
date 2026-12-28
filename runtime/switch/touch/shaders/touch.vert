#version 450
layout(push_constant) uniform P { vec4 rect, uv, color; } p;    /* x0 y0 x1 y1 in clip space; same of the picture */
layout(location = 0) out vec2 at;
void main()
{
    const vec2 k = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1);
    gl_Position = vec4(mix(p.rect.xy, p.rect.zw, k), 0.0, 1.0);
    at = mix(p.uv.xy, p.uv.zw, k);
}
