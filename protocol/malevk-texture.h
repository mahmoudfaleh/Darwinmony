#pragma once
#include "malevk.h"
#include <string.h>

namespace malevk {
constexpr u32 TextureMagic=0x3154584d, DualMagic=0x3254584d, MaxEdge=128, MaxShaderWords=4096;
constexpr u32 MaxPixels=MaxEdge*MaxEdge;
// Program records carry shaders followed by one interleaved vertex stream
// and indices normalized to uint32. All sizes below are in bytes.
constexpr u32 ProgramMagic=0x3354584d;
struct Geometry {
    u32 topology,cull,front,mask,blend,components,stride,offset,vertices,indices;
    // A zero-by-zero record references input attachment zero, with no inline pixels.
    struct Sample {u32 set,binding,w,h;};
    u32 samples;
    Sample images[2];
    u32 imageBytes()const{
        u32 n=0;
        for(u32 i=0;i<samples;i++)n+=images[i].w*images[i].h*4;
        return n;
    }
    bool valid()const{
        if(samples>2)return false;
        for(u32 i=0;i<samples;i++){
            auto s=images[i];
            if((!s.w)!=(!s.h)||s.w>MaxEdge||s.h>MaxEdge||s.set>=4||s.binding>=1024)return false;
        }
        return topology>=1&&topology<=5&&cull<=3&&front<=1&&mask<=15&&blend<=2&&
            vertices<=65536&&indices<=65536&&!(vertices%4)&&!(indices%4)&&
            (components?(components>=2&&components<=4&&stride<=2048&&stride%4==0&&
              offset<=stride&&offset%4==0&&components*4<=stride-offset):!vertices);
    }
};
struct Upload {
    u32 magic,width,height,vsBytes,fsBytes;
    u32 data[2*MaxShaderWords+2*MaxPixels];
    u32 count() const {return magic==ProgramMagic?0:magic==DualMagic?2:1;}
    u32 bytes() const {return 20+vsBytes+fsBytes+(count()?width*height*4*count():width);}
    bool valid(u32 size) const {
        if(size<20||size>sizeof(*this)||vsBytes<20 || fsBytes<20 ||
           vsBytes%4 || fsBytes%4 || vsBytes>4*MaxShaderWords || fsBytes>4*MaxShaderWords ||
           size!=bytes())return false;
        if(magic==ProgramMagic){
            if(width<sizeof(Geometry)||width>2*MaxPixels*4||height>=MaxPrograms)return false;
            Geometry g;
            memcpy(&g,data+(vsBytes+fsBytes)/4,sizeof g);
            if(!g.valid()||width!=sizeof(g)+g.vertices+g.indices+g.imageBytes())return false;
        }else if((magic!=TextureMagic&&magic!=DualMagic)||!width||!height||width>MaxEdge||height>MaxEdge)return false;
        for(u32 i=0;i<2;i++){
            auto code=data+(i?vsBytes/4:0);
            if(code[0]!=0x07230203 || code[1]>0x10300 || code[4] || !code[3] || code[3]>4096)return false;
        }
        return true;
    }
};
}
