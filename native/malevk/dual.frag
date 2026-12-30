#version 450
layout(set=0,binding=0) uniform sampler2D tile;
layout(set=0,binding=1) uniform sampler2D stripe;
layout(location=0) in vec4 tint;
layout(location=1) in vec2 uv;
layout(location=0) out vec4 pixel;
void main(){
    vec4 a=texture(tile,uv);
    vec4 b=texture(stripe,uv);
    pixel=tint*vec4(mix(a.rgb,b.rgb,step(0.5,uv.x)),1.0);
}
