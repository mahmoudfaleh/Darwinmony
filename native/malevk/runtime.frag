#version 450
#extension GL_EXT_nonuniform_qualifier : require
layout(set=0,binding=7) uniform sampler2D tiles[];
layout(location=0) out vec4 pixel;
void main(){ pixel=texture(tiles[nonuniformEXT(gl_FragCoord.x<128.0?3:511)],vec2(0.5)); }
