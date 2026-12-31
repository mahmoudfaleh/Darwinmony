#version 450
layout(location=0) in vec2 position;
layout(location=1) in uint enabled;
layout(location=2) in float scale;
layout(push_constant) uniform Params { vec4 color; mat2 transform; } pc;
layout(location=0) out vec4 tint[2];
void main(){ gl_Position=vec4(pc.transform*position*scale,0,1); tint[0]=pc.color; tint[1]=vec4(float(enabled)); }
