#pragma once
#include <stdlib.h>
#include <spirv-tools/libspirv.h>
#include "malevk-texture.h"
namespace malevk {
// Vulkan validation is per module. Additionally restrict resource declarations
// to the binding model and stage pair implemented by this renderer.
inline bool stageValid(const u32* code,u32 words,bool fragment,u32 count){
    auto context=spvContextCreate(SPV_ENV_VULKAN_1_1);
    if(!context)return false;
    auto status=spvValidateBinary(context,code,words,nullptr);
    spvContextDestroy(context);
    if(status!=SPV_SUCCESS)return false;
    struct Id {u32 set,binding,element,kind,location,offsets,stride,constant;};
    auto ids=(Id*)calloc(code[3],sizeof(Id));
    if(!ids)return false;
    bool entry=false,ok=true;
    u32 seen=0,outputs=0;
    for(u32 i=5;i<words && ok;){
        auto p=code+i;
        u32 n=p[0]>>16;
        switch(p[0]&65535){
        case 17: ok=p[1]==1;break; // Shader capability only
        case 15:
            ok=!entry && p[1]==(fragment?4u:0u) && !strcmp((const char*)(p+3),"main");
            entry=true;break;
        case 71: // OpDecorate
            if(p[2]==6)ids[p[1]].stride=p[3];
            if(p[2]==34)ids[p[1]].set=p[3]+1;
            if(p[2]==33)ids[p[1]].binding=p[3]+1;
            if(p[2]==30)ids[p[1]].location=p[3]+1;
            break;
        case 72: // OpMemberDecorate Offset
            if(p[3]==35 && p[2]<2 && p[4]==48*p[2])ids[p[1]].offsets|=1u<<p[2];
            break;
        case 73:case 74:case 75:ok=false;break; // no decoration groups
        case 22: if(p[2]==32)ids[p[1]].kind=10;break;
        case 23: if(ids[p[2]].kind==10 && p[3]<=4)ids[p[1]].kind=10+p[3];break;
        case 43: if(n==4)ids[p[2]].constant=p[3];break;
        case 28:
            if(ids[p[2]].kind==14 && ids[p[3]].constant==3 && ids[p[1]].stride==16)
                ids[p[1]].kind=20;
            break;
        case 30:
            if(n==4 && ids[p[1]].offsets==3 && ids[p[2]].kind==20 && ids[p[3]].kind==14)
                ids[p[1]].kind=21;
            break;
        case 25: // non-arrayed, non-MSAA, sampled 2D
            if(ids[p[2]].kind==10 && p[3]==1 && !p[4] && !p[5] && !p[6] && p[7]==1)ids[p[1]].kind=1;
            break;
        case 27: if(ids[p[2]].kind==1)ids[p[1]].kind=2;break;
        case 32: ids[p[1]].element=p[3];break;
        case 59:{
            auto& v=ids[p[2]];
            u32 type=ids[ids[p[1]].element].kind;
            switch(p[3]){
            case 0:
                ok=fragment && v.set==1 && v.binding && v.binding<=count &&
                   type==2 && !(seen&(1u<<(v.binding-1)));
                if(ok)seen|=1u<<(v.binding-1);
                break;
            case 1: // VertexIndex or fragment varyings
                if(v.location)ok=fragment && ((v.location==1&&type==14)||(v.location==2&&type==12));
                break;
            case 3:
                if(v.location){
                    ok=(v.location==1&&type==14)||(!fragment&&v.location==2&&type==12);
                    if(ok)outputs|=1u<<(v.location-1);
                }
                break;
            case 6:case 7:break;
            case 9:ok=!fragment && type==21;break;
            default:ok=false;
            }
            break;
        }
        default:break;
        }
        i+=n;
    }
    free(ids);
    return ok && entry && (fragment ? outputs==1 && seen==(1u<<count)-1 : outputs==3);
}
}
