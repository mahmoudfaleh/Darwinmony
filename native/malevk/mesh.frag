#version 450
layout(set=0,binding=7) uniform sampler2D image0;
layout(location=0) in vec4 tint;
layout(location=0) out vec4 pixel;
void main(){ pixel=texture(image0,vec2(0.5))*tint; }
