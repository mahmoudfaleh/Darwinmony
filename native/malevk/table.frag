#version 450
layout(set=0,binding=7) uniform sampler2D tiles[512];
layout(push_constant) uniform Params { vec4 color; } pc;
layout(location=0) out vec4 pixel;
layout(constant_id=9) const int selected=3;
void main(){ pixel=texture(tiles[pc.color.g>0.5?selected:3],vec2(0.5)); }
