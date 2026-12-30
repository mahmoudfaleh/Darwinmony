#version 450
layout(set=0,binding=0) uniform sampler2D surface;
layout(location=0) in vec4 tint;
layout(location=1) in vec2 uv;
layout(location=0) out vec4 pixel;
void main(){ pixel=tint*texture(surface,uv); }
