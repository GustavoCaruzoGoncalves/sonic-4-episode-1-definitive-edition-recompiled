#version 450
layout(push_constant) uniform P { vec4 rect; ivec2 origin; } p;   /* rect: clip space x0 y0 x1 y1 */
void main()
{
    gl_Position = vec4((gl_VertexIndex & 1) != 0 ? p.rect.z : p.rect.x,
                       (gl_VertexIndex & 2) != 0 ? p.rect.w : p.rect.y, 0.0, 1.0);
}
