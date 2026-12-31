#pragma once
#include "disp.h"
#include <string.h>

// One complete render pass per SOCK_SEQPACKET record.
// No pointers, native handles or driver-specific structures cross the wire.
namespace malevk {
enum Opcode : u32 { Begin=1, Bind, Viewport, Scissor, Push, Draw, End, DrawArrays, DrawIndexed, ProgramPush, ProgramPushHigh, FloatViewport, ClearRect };
constexpr u32 MaxPrograms=8;
constexpr u32 Magic=0x314b564d, MaxOps=512;
// A zero route is the original single-target pass. Otherwise the two
// framebuffer attachments are in guest order. Input index zero can refer
// to either attachment. Load/clear masks use framebuffer indices.
struct Route {
    u32 bits;
    u32 colors()const{return bits?bits&3:1;}
    u32 first()const{return (bits>>2)&1;}
    u32 input()const{return (bits>>3)&3;} // 0 absent, 1 first, 2 second
    u32 loads()const{return (bits>>5)&3;}
    u32 clears()const{return (bits>>7)&3;}
    bool valid()const{
        if(!bits)return true;
        return bits<512&&input()<=2&&!(loads()&clears())&&
            (colors()==2||(colors()==1&&input()==2-first()));
    }
};
struct Op { u32 code; u32 data[16]; };
struct Batch {
    u32 magic, count, width, height;
    Op ops[MaxOps];
    u32 bytes()const { return 16+count*sizeof(Op); }
};
static_assert(sizeof(Op)==68 && sizeof(Batch)==16+68*MaxOps);
struct PushData { float pos[3][4], color[4]; };
static_assert(sizeof(PushData)==64);
inline bool validArea(u32 x,u32 y,u32 width,u32 height,u32 w,u32 h){
    return x<w&&y<h&&width&&height&&width<=w-x&&height<=h-y;
}
inline bool valid(const Batch& b,u32 bytes,u32 w,u32 h){
    if(bytes<16 || b.magic!=Magic || !w || !h || w>16384 || h>16384 ||
       b.width!=w || b.height!=h || b.count<2 || b.count>MaxOps ||
       bytes!=b.bytes() || b.ops[0].code!=Begin || b.ops[b.count-1].code!=End) return false;
    unsigned state=0; u32 budget=1048576;
    for(u32 i=0;i<b.count;i++){
        const Op& op=b.ops[i];
        auto d=op.data;
        switch(op.code){
        case Begin:
            if(i||d[4]>1||!Route{d[9]}.valid())return false;
            if(d[9]){
                if(d[4]!=bool(Route{d[9]}.loads()&1))return false;
                for(u32 k=10;k<14;k++)if((d[k]&0x7fffffff)>0x41800000)return false;
            }
            if((d[5]|d[6]|d[7]|d[8])&&!validArea(d[5],d[6],d[7],d[8],w,h))return false;
            break;
        case Bind: if(!d[0]||d[0]>MaxPrograms)return false; state|=1; break;
        case ClearRect:{
            auto area=b.ops[0].data;
            if(d[8]>=Route{area[9]}.colors())return false;
            if(!validArea(d[0],d[1],d[2],d[3],w,h))return false;
            if(area[7]&&(d[0]<area[5]||d[1]<area[6]||d[0]+d[2]>area[5]+area[7]||d[1]+d[3]>area[6]+area[8]))return false;
            for(u32 j=4;j<8;j++)if((d[j]&0x7fffffff)>0x41800000)return false;
            break;
        }
        case FloatViewport:{
            float v[6];memcpy(v,d,sizeof v);
            auto bound=[](float x){return x>=-16384&&x<=16384;};
            if(!bound(v[0])||!bound(v[1])||!bound(v[2])||!bound(v[3])||v[2]<=0||!v[3]||
               !bound(v[0]+v[2])||!bound(v[1]+v[3])||
               !(v[4]>=0&&v[4]<=1&&v[5]>=0&&v[5]<=1))return false;
            state|=2;break;
        }
        case Viewport:
            if(!validArea(d[0],d[1],d[2],d[3],w,h))return false;
            state|=2;break;
        case Scissor:
            if(d[0]>w||d[1]>h||d[2]>w-d[0]||d[3]>h-d[1])return false;
            state|=4;break;
        case ProgramPush: if(!(state&1))return false;state|=8;break;
        case ProgramPushHigh: if(!i||b.ops[i-1].code!=ProgramPush)return false;break;
        case Push: state|=8; break;
        case Draw: if(state!=15 || d[0]!=3 || d[1]!=1 || d[2] || d[3])return false; break;
        case DrawArrays: case DrawIndexed:
            if(state!=15||!d[0]||!d[1]||d[0]>budget/d[1]||d[2]>0x7fffffffu-d[0]||
               d[3]>0x7fffffffu-d[1])return false;
            budget-=d[0]*d[1];break;
        case End: if(i+1!=b.count)return false; break;
        default: return false;
        }
        if(op.code==Push || op.code==Begin)
            for(unsigned k=0;k<(op.code==Push?16u:4u);k++)
                if((d[k]&0x7fffffff)>0x41800000)return false; // finite, magnitude <=16
    }
    return true;
}
}
