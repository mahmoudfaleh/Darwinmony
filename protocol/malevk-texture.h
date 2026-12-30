#pragma once
#include "disp.h"
#include <string.h>

namespace malevk {
constexpr u32 TextureMagic=0x3154584d, DualMagic=0x3254584d, MaxEdge=128, MaxShaderWords=4096;
constexpr u32 MaxPixels=MaxEdge*MaxEdge;
struct Upload {
    u32 magic,width,height,vsBytes,fsBytes;
    u32 data[2*MaxShaderWords+2*MaxPixels];
    u32 count() const {return magic==DualMagic?2:1;}
    u32 bytes() const {return 20+vsBytes+fsBytes+width*height*4*count();}
    bool valid(u32 size) const {
        if(size<20 || (magic!=TextureMagic && magic!=DualMagic) || !width || !height ||
           width>MaxEdge || height>MaxEdge || vsBytes<20 || fsBytes<20 ||
           vsBytes%4 || fsBytes%4 || vsBytes>4*MaxShaderWords || fsBytes>4*MaxShaderWords ||
           size!=bytes())return false;
        for(u32 i=0;i<2;i++){
            auto code=data+(i?vsBytes/4:0);
            if(code[0]!=0x07230203 || code[1]>0x10300 || code[4] || !code[3] || code[3]>4096)return false;
        }
        return true;
    }
};
}
