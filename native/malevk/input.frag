#version 450
layout(input_attachment_index=0,set=0,binding=7) uniform subpassInput prior;
layout(location=0) out vec4 pixel;
void main(){ pixel=subpassLoad(prior).ggba; }
