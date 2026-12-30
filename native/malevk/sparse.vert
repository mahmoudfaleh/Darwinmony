#version 450
layout(push_constant) uniform Shape { vec4 a; vec4 b; vec4 c; } pc;
layout(location=5) out vec2 coord;
void main(){
    vec4 position=gl_VertexIndex==0?pc.a:(gl_VertexIndex==1?pc.b:pc.c);
    gl_Position=position;
    coord=position.xy*0.5+0.5;
}
