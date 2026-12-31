#pragma once
#include "malevk.h"
#include <string.h>

namespace malevk {
constexpr u32 TextureMagic=0x3154584d, DualMagic=0x3254584d, MaxEdge=128, MaxShaderWords=8192;
constexpr u32 MaxPixels=MaxEdge*MaxEdge;
// Program records carry shaders followed by one interleaved vertex stream
// and indices normalized to uint32. All sizes below are in bytes.
constexpr u32 ProgramMagic=0x3654584d;
constexpr u32 MaxTable=512;
constexpr u32 MaxBlocks=16,MaxBindings=MaxBlocks+2;
constexpr u32 UniformBytes=16384,StorageBytes=65536;
// Core VkFormat groups. The type code matches SPIR-V float/sint/uint
// reflection. Normalized, scaled and half formats feed float inputs.
struct VertexType {u32 bytes,alignment,kind;};
inline VertexType vertexType(u32 f){
    u32 count=0,bytes=0,type=10,align=1;
    if((f>=9&&f<=50)||(f>=70&&f<=97)){
        u32 base=f>=70?70:9,mode=(f-base)%7;
        if(mode==6&&base==9)return {}; // sRGB
        count=(f-base)/7+1;if(count>3)count=count==4&&base==9?3:4;
        align=base==70?2:1;bytes=count*align;
        if(mode==4)type=30;
        if(mode==5)type=20;
    }else if(f>=98&&f<=109){
        count=(f-98)/3+1;align=4;bytes=count*4;
        type=(f-98)%3==0?30:(f-98)%3==1?20:10;
    }else if(f>=51&&f<=69&&f!=57){
        count=bytes=align=4;
        u32 mode=f<57?f-51:(f-58)%6;
        if(mode==4)type=30;
        if(mode==5)type=20;
    }else return {};
    return {bytes,align,type+(count==1?0:count)};
}
struct Geometry {
    u32 topology,cull,front,mask,blend,components,stride,offset,vertices,indices,vertexFormat;
    u32 srcColor,dstColor,colorOp,srcAlpha,dstAlpha,alphaOp;
    float constants[4];
    // A zero-by-zero record references input attachment zero, with no inline pixels.
    struct Sample {u32 set,binding,w,h,sampler;};
    u32 samples;
    Sample images[2];
    // Sparse combined samplers. Zero extents are holes, never input attachments.
    struct Entry {u8 w,h;unsigned short sampler;};
    u32 tableSet,tableBinding,tableCount;
    Entry table[MaxTable];
    u32 tableBytes()const{
        u32 n=0;
        for(u32 i=0;i<tableCount;i++)n+=table[i].w*table[i].h*4;
        return n;
    }
    // Read-only buffer snapshots follow the sampled image payload.
    struct Block {u32 set,binding,type,bytes;};
    u32 blocks;
    Block buffers[MaxBlocks];
    u32 blockBytes()const{
        u32 n=0;
        for(u32 i=0;i<blocks;i++)n+=buffers[i].bytes;
        return n;
    }
    u32 imageBytes()const{
        u32 n=tableBytes();
        for(u32 i=0;i<samples;i++)n+=images[i].w*images[i].h*4;
        return n;
    }
    bool valid()const{
        if(samples>2||blocks>MaxBlocks||tableCount>MaxTable)return false;
        if(tableCount){
            if(tableSet>=4||tableBinding>=1024||!tableBytes())return false;
            for(u32 i=0;i<tableCount;i++){
                auto t=table[i];
                if(t.w>MaxEdge||t.h>MaxEdge||(!t.w)!=(!t.h)||t.sampler>=384)return false;
            }
            for(u32 i=0;i<samples;i++)if(images[i].set==tableSet&&images[i].binding==tableBinding)return false;
            for(u32 i=0;i<blocks;i++)if(buffers[i].set==tableSet&&buffers[i].binding==tableBinding)return false;
        }
        for(u32 i=0;i<blocks;i++){
            auto b=buffers[i];
            if(b.set>=4||b.binding>=1024||(b.type!=6&&b.type!=7)||!b.bytes||
               b.bytes>(b.type==6?UniformBytes:StorageBytes))return false;
            for(u32 j=0;j<i;j++)if(buffers[j].set==b.set&&buffers[j].binding==b.binding)return false;
            for(u32 j=0;j<samples;j++)if(images[j].set==b.set&&images[j].binding==b.binding)return false;
        }
        for(u32 i=0;i<samples;i++){
            auto s=images[i];
            if(s.sampler>=384||(!s.w)!=(!s.h)||s.w>MaxEdge||s.h>MaxEdge||s.set>=4||s.binding>=1024)return false;
        }
        auto vt=vertexType(vertexFormat);
        return topology>=1&&topology<=5&&cull<=3&&front<=1&&mask<=15&&blend<=1&&
            srcColor<=14&&dstColor<=14&&srcAlpha<=14&&dstAlpha<=14&&colorOp<=4&&alphaOp<=4&&
            vertices<=65536&&indices<=65536&&!(vertices%4)&&!(indices%4)&&
            (components?(vt.bytes&&components==vt.kind&&stride<=2048&&stride%vt.alignment==0&&
              offset<=stride&&offset%vt.alignment==0&&vt.bytes<=stride-offset):!vertices&&!vertexFormat);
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
            if(!g.valid()||width!=sizeof(g)+g.vertices+g.indices+g.imageBytes()+g.blockBytes())return false;
        }else if((magic!=TextureMagic&&magic!=DualMagic)||!width||!height||width>MaxEdge||height>MaxEdge)return false;
        for(u32 i=0;i<2;i++){
            auto code=data+(i?vsBytes/4:0);
            if(code[0]!=0x07230203 || code[1]>0x10300 || code[4] || !code[3] || code[3]>4096)return false;
        }
        return true;
    }
};
}
