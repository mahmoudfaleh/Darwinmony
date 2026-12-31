#pragma once
#include "malevk.h"
#include <string.h>
#include <stdlib.h>

namespace malevk {
constexpr u32 TextureMagic=0x3154584d, DualMagic=0x3254584d, MaxEdge=128, MaxShaderWords=8192;
constexpr u32 MaxPixels=MaxEdge*MaxEdge;
// Program records carry shaders followed by packed vertex and instance streams
// and indices normalized to uint32. All sizes below are in bytes.
constexpr u32 ProgramMagic=0x3754584d;
constexpr u32 MaxTable=512;
constexpr u32 MaxBlocks=16,MaxBindings=64,MaxSamples=16;
constexpr u32 UniformBytes=16384,StorageBytes=1u<<20,StreamBytes=1u<<20;
constexpr u32 ProgramBytes=4u<<20,BulkMagic=0x314b4c42;
struct BulkHeader {u32 magic,size;};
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
constexpr u32 MaxAttributes=16,MaxStreams=8;
struct Geometry {
    u32 topology,cull,front,mask,blend,attributes,vertices,indices;
    struct Attribute {u32 location,binding,format,offset;} attrs[MaxAttributes];
    struct Stream {u32 stride,rate,base,count;} streams[MaxStreams];
    // Only the last attribute of the final element needs to be present.
    u32 footprint(u32 binding)const{
        u32 bytes=0;
        for(u32 j=0;j<attributes;j++)if(attrs[j].binding==binding){
            auto end=attrs[j].offset+vertexType(attrs[j].format).bytes;
            if(bytes<end)bytes=end;
        }
        return bytes;
    }
    bool validStreams(bool layout)const{
        if(attributes>MaxAttributes)return false;
        u32 seen=0;
        for(u32 i=0;i<attributes;i++){
            auto a=attrs[i];auto vt=vertexType(a.format);
            if(!vt.bytes||a.location>=MaxAttributes||a.binding>=MaxStreams||
               a.offset>2047||a.offset%vt.alignment||(seen&(1u<<a.location)))return false;
            seen|=1u<<a.location;
            if(streams[a.binding].stride%vt.alignment)return false;
        }
        u64 pos=0;
        for(u32 b=0;b<MaxStreams;b++){
            auto s=streams[b];auto bytes=footprint(b);
            if(s.rate>1||s.stride>2048)return false;
            if(!bytes||layout){if(s.count||s.base)return false;continue;}
            if(!s.count||s.base!=pos)return false;
            pos+=(u64(s.count-1)*s.stride+bytes+3)&~3ull;
        }
        return pos==vertices;
    }
    u32 srcColor,dstColor,colorOp,srcAlpha,dstAlpha,alphaOp;
    float constants[4];
    struct Blend {
        u32 mask,blend,srcColor,dstColor,colorOp,srcAlpha,dstAlpha,alphaOp;
        bool valid()const{
            return mask<=15&&blend<=1&&srcColor<=14&&dstColor<=14&&srcAlpha<=14&&dstAlpha<=14&&colorOp<=4&&alphaOp<=4;
        }
    };
    u32 dual;
    Blend second;
    // A zero-by-zero record references input attachment zero, with no inline pixels.
    struct Sample {u32 set,binding,w,h,sampler;};
    u32 samples;
    Sample images[MaxSamples];
    bool hasInput()const{
        for(u32 i=0;i<samples;i++)if(!images[i].w)return true;
        return false;
    }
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
    bool valid(bool layout=false)const{
        if(samples>MaxSamples||blocks>MaxBlocks||tableCount>MaxTable)return false;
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
        return dual<=1&&second.valid()&&topology>=1&&topology<=5&&cull<=3&&front<=1&&mask<=15&&blend<=1&&
            srcColor<=14&&dstColor<=14&&srcAlpha<=14&&dstAlpha<=14&&colorOp<=4&&alphaOp<=4&&
            vertices<=StreamBytes&&indices<=StreamBytes&&!(vertices%4)&&!(indices%4)&&
            validStreams(layout);
    }
};
struct Upload {
    u32 magic,width,height,vsBytes,fsBytes;
    u32 data[2*MaxShaderWords+ProgramBytes/4];
    u32 count() const {return magic==ProgramMagic?0:magic==DualMagic?2:1;}
    u32 bytes() const {return 20+vsBytes+fsBytes+(count()?width*height*4*count():width);}
    bool valid(u32 size) const {
        if(size<20||size>sizeof(*this)||vsBytes<20 || fsBytes<20 ||
           vsBytes%4 || fsBytes%4 || vsBytes>4*MaxShaderWords || fsBytes>4*MaxShaderWords ||
           size!=bytes())return false;
        if(magic==ProgramMagic){
            if(width<sizeof(Geometry)||width>ProgramBytes||height>=MaxPrograms)return false;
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
// The bounded packet is deliberately off the render thread stack.
struct UploadStorage {
    Upload* data=(Upload*)malloc(sizeof(Upload));
    UploadStorage()=default;
    UploadStorage(const UploadStorage&)=delete;
    UploadStorage& operator=(const UploadStorage&)=delete;
    ~UploadStorage(){free(data);}
};
}
