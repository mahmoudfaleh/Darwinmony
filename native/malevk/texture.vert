#version 450
layout(push_constant) uniform Params { vec4 pos[3]; vec4 color; } pc;
layout(location=0) out vec4 tint;
layout(location=1) out vec2 uv;
void main(){
    gl_Position=pc.pos[gl_VertexIndex];
    uv=gl_Position.xy*0.5+0.5;
    tint=pc.color;
}
