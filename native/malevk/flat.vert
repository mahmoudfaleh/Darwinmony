#version 450
layout(push_constant) uniform Params { vec4 pos[3]; vec4 color; } pc;
layout(location=0) out vec4 tint;
void main(){ gl_Position=pc.pos[gl_VertexIndex]; tint=pc.color; }
