#version 450
layout(location=0) in vec4 tint[2];
layout(location=0) out vec4 color;
layout(location=1) out float coverage;
void main(){color=tint[0]*tint[1];coverage=0.5;}
