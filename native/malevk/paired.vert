#version 450
layout(location=0) in vec2 position;
layout(location=1) in uint enabled;
layout(location=2) in float scale;
layout(push_constant) uniform Params { vec4 color; } pc;
layout(location=0) out vec4 tint;
void main(){ gl_Position=vec4(position*scale,0,1); tint=pc.color*float(enabled); }
