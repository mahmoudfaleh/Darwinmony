#version 450
layout(location=0) in vec2 position;
layout(location=0) out vec4 tint;
layout(set=0,binding=0,std430) readonly buffer Colors { vec4 color; } colors;
layout(set=0,binding=6,std140) uniform Scale { vec4 factor; } scale;
void main(){
    gl_Position=vec4(position,0,1);
    tint=colors.color*scale.factor;
}
