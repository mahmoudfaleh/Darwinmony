#version 450
layout(location=0) in vec2 position;
layout(push_constant) uniform Params { vec4 color; } pc;
layout(location=0) out vec4 tint;
void main(){ gl_Position=vec4(position,0,1); tint=pc.color; }
