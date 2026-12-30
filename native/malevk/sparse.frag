#version 450
layout(set=3,binding=17) uniform sampler2D stripe;
layout(set=1,binding=7) uniform sampler2D tile;
layout(location=5) in vec2 coord;
layout(location=0) out vec4 pixel;
layout(push_constant) uniform Color { layout(offset=48) vec4 tint; } pc;
void main(){
    vec4 a=texture(tile,coord);
    vec4 b=texture(stripe,coord.yx);
    pixel=pc.tint*vec4(mix(a.rgb,b.rgb,step(0.5,coord.x)),1);
}
