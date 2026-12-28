#version 450
#extension GL_EXT_samplerless_texture_functions : require
/* One picture pixel to one screen pixel: nothing is filtered, so text stays sharp. */
layout(push_constant) uniform P { vec4 rect; ivec2 origin; } p;
layout(set = 0, binding = 0) uniform mediump texture2D picture;
layout(location = 0) out mediump vec4 color;
void main() { color = texelFetch(picture, ivec2(gl_FragCoord.xy) - p.origin, 0); }
