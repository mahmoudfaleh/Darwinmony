#pragma once
#include "disp.h"
#include <string.h>

namespace malevk {
constexpr u32 TextureMagic=0x3154584d, MaxEdge=128, MaxShaderWords=1024;
constexpr u32 MaxPixels=MaxEdge*MaxEdge;
// The two modules are part of the first sampled-image ABI. Reject other
// layouts before invoking the platform compiler.
static constexpr u32 textureVs[]={
#include "../native/malevk/texture.vert.inc"
};
static constexpr u32 textureFs[]={
#include "../native/malevk/texture.frag.inc"
};
static_assert(sizeof(textureVs)+sizeof(textureFs)<=8*MaxShaderWords);
struct Upload {
    u32 magic,width,height,vsBytes,fsBytes;
    u32 data[2*MaxShaderWords+MaxPixels];
    u32 bytes() const {return 20+vsBytes+fsBytes+width*height*4;}
    bool valid(u32 size) const {
        return size>=20 && magic==TextureMagic && width && height && width<=MaxEdge &&
            height<=MaxEdge && vsBytes==sizeof(textureVs) && fsBytes==sizeof(textureFs) &&
            size==bytes() && !memcmp(data,textureVs,vsBytes) &&
            !memcmp(data+vsBytes/4,textureFs,fsBytes);
    }
};
}
