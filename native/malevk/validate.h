#pragma once
#include <stdlib.h>
#include <spirv-tools/libspirv.h>
#include "malevk-texture.h"

namespace malevk {
// The transport orders images by (set,binding). Reflection preserves the
// actual guest numbers, including holes, when building host descriptor sets.
struct ShaderLayout {
    struct Slot {u32 set,binding,stages;bool input;};
    Slot slots[MaxSamples]{},table{};
    u32 outputs=0,length=0;
    bool nonUniform=false,runtime=false;
    bool array(u32 set,u32 binding,u32 stage,u32 size){
        if(!length||table.set!=set||table.binding!=binding||size>length||(table.stages&stage))return false;
        table.stages|=stage;
        return true;
    }
    Geometry::Block buffers[MaxBlocks]{};
    u32 stages[MaxBlocks]{},blocks=0;
    bool block(u32 set,u32 binding,u32 type,u32 stage){
        for(u32 i=0;i<blocks;i++){
            auto b=buffers[i];
            if(b.set==set&&b.binding==binding){
                if(type!=b.type||(stages[i]&stage))return false;
                stages[i]|=stage;
                return true;
            }
        }
        return false;
    }
    u32 count=0,sets=0,inputs[MaxAttributes]{};
    u32 varyings[16]{};
    bool add(u32 set,u32 binding,u32 stage,bool input){
        if(set>=4 || binding>=1024)return false;
        for(u32 i=0;i<count;i++){
            auto& s=slots[i];
            if(s.set==set && s.binding==binding){
                if(s.input!=input||(s.stages&stage))return false;
                s.stages|=stage;
                return true;
            }
        }
        if(count==MaxSamples)return false;
        u32 j=count++;
        while(j&&(slots[j-1].set>set||(slots[j-1].set==set&&slots[j-1].binding>binding))){
            slots[j]=slots[j-1];j--;
        }
        slots[j]={set,binding,stage,input};
        sets=slots[count-1].set+1;
        return true;
    }
    bool stage(const u32* code,u32 words,bool fragment){
        auto context=spvContextCreate(SPV_ENV_VULKAN_1_1);
        if(!context)return false;
        auto status=spvValidateBinary(context,code,words,nullptr);
        spvContextDestroy(context);
        if(status!=SPV_SUCCESS)return false;
        struct Id {
            u32 inputIndex,set,binding,element,kind,location,stride,constant,size;
            u32 offset[16],matrixStride[16],rows,columns,rowMajor;
            u32 blockKind,readOnly,members;
        };
        auto ids=(Id*)calloc(code[3],sizeof(Id));
        if(!ids)return false;
        bool entry=false,ok=true,color=false;
        for(u32 i=5;i<words && ok;){
            auto p=code+i;
            u32 n=p[0]>>16;
            switch(p[0]&65535){
            case 17:
                if(p[1]==5301||p[1]==5307)nonUniform=true;
                else if(p[1]==5302)runtime=true;
                else ok=p[1]==1||p[1]==29||(fragment&&p[1]==40);
                break;
            case 15:
                ok=!entry && p[1]==(fragment?4u:0u) && !strcmp((const char*)(p+3),"main");
                entry=true;break;
            case 71: // OpDecorate
                if(p[2]==2||p[2]==3)ids[p[1]].blockKind=p[2];
                if(p[2]==24)ids[p[1]].readOnly=~0u;
                if(p[2]==43)ids[p[1]].inputIndex=p[3]==0?1:2;
                if(p[2]==6)ids[p[1]].stride=p[3];
                if(p[2]==34)ids[p[1]].set=p[3]+1;
                if(p[2]==33)ids[p[1]].binding=p[3]+1;
                if(p[2]==30)ids[p[1]].location=p[3]+1;
                if(p[2]==31||p[2]==32)ok=false; // component packing or dual source
                break;
            case 72:
                if(p[3]==24&&p[2]<32)ids[p[1]].readOnly|=1u<<p[2];
                if(p[3]==7&&p[2]<16&&p[4]<=128)ids[p[1]].matrixStride[p[2]]=p[4];
                if(p[3]==4&&p[2]<16)ids[p[1]].rowMajor|=1u<<p[2];
                if(p[3]==35 && p[2]<16 && p[4]<128)ids[p[1]].offset[p[2]]=p[4]+1;
                break;
            case 73:case 74:case 75:ok=false;break;
            case 21:case 22:
                if(p[2]==32){
                    ids[p[1]].kind=(p[0]&65535)==22?10u:(p[3]?20u:30u);
                    ids[p[1]].size=4;
                }
                break;
            case 23:
                if(ids[p[2]].size==4 && p[3]<=4){
                    ids[p[1]].kind=ids[p[2]].kind+p[3];
                    ids[p[1]].size=4*p[3];
                }
                break;
            case 24:{ // OpTypeMatrix
                auto& col=ids[p[2]];auto& m=ids[p[1]];
                if(col.kind>=12&&col.kind<=14&&p[3]>=2&&p[3]<=4){
                    m.rows=col.kind-10;m.columns=p[3];m.kind=col.kind;
                }
                break;
            }
            case 43:if(n==4)ids[p[2]].constant=p[3];break;
            case 29: // OpTypeRuntimeArray
                if(ids[p[2]].kind==2)ids[p[1]].kind=4;
                break;
            case 28:{
                auto& a=ids[p[1]];
                u32 len=ids[p[3]].constant,sz=ids[p[2]].size;
                if(ids[p[2]].kind==2){
                    if(!len||len>MaxTable){ok=false;break;}
                    a.kind=4;a.constant=len;
                }
                if(len&&len<=16&&ids[p[2]].kind>=10&&!ids[p[2]].columns){
                    a.kind=ids[p[2]].kind;a.columns=len;
                }
                if(len&&len<=16&&sz&&a.stride>=sz&&a.stride<=128)a.size=(len-1)*a.stride+sz;
                break;
            }
            case 30:{ // Struct extent from declared member offsets
                auto& s=ids[p[1]];
                s.members=n-2;
                u32 extent=0;
                if(n>18)break;
                for(u32 j=2;j<n;j++){
                    u32 offset=s.offset[j-2],sz=ids[p[j]].size;
                    auto& field=ids[p[j]];
                    if(field.columns&&field.rows){
                        auto stride=s.matrixStride[j-2];
                        bool row=s.rowMajor&(1u<<(j-2));
                        u32 count=row?field.rows:field.columns;
                        u32 width=4*(row?field.columns:field.rows);
                        if(stride>=width)sz=(count-1)*stride+width;
                    }
                    if(!offset||!sz||offset-1+sz>128){extent=0;break;}
                    if(extent<offset-1+sz)extent=offset-1+sz;
                }
                s.size=extent;
                break;
            }
            case 25:
                if(fragment&&ids[p[2]].kind==10&&p[3]==6&&!p[4]&&!p[5]&&!p[6]&&p[7]==2)ids[p[1]].kind=3;
                if(ids[p[2]].kind==10 && p[3]==1 && !p[4] && !p[5] && !p[6] && p[7]==1)ids[p[1]].kind=1;
                break;
            case 27:if(ids[p[2]].kind==1)ids[p[1]].kind=2;break;
            case 32:ids[p[1]].element=p[3];break;
            case 59:{
                auto& v=ids[p[2]];
                auto& type=ids[ids[p[1]].element];
                switch(p[3]){
                case 0:
                    if(type.kind==4){
                        ok=v.set&&v.binding&&array(v.set-1,v.binding-1,
                            fragment?VK_SHADER_STAGE_FRAGMENT_BIT:VK_SHADER_STAGE_VERTEX_BIT,type.constant);
                        break;
                    }
                    ok=v.set && v.binding && (type.kind==2||(type.kind==3&&v.inputIndex==1)) && add(v.set-1,v.binding-1,
                        fragment?VK_SHADER_STAGE_FRAGMENT_BIT:VK_SHADER_STAGE_VERTEX_BIT,type.kind==3);
                    break;
                case 2:case 12:{
                    // Uniform + BufferBlock (SPIR-V 1.0) or StorageBuffer + Block.
                    bool storage=p[3]==12||type.blockKind==3;
                    bool readOnly=v.readOnly||type.readOnly==~0u||
                        (type.members<32&&type.readOnly==((1u<<type.members)-1));
                    ok=v.set&&v.binding&&type.blockKind&&(!storage||readOnly)&&
                        block(v.set-1,v.binding-1,storage?VK_DESCRIPTOR_TYPE_STORAGE_BUFFER:VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
                              fragment?VK_SHADER_STAGE_FRAGMENT_BIT:VK_SHADER_STAGE_VERTEX_BIT);
                    break;
                }
                case 1:case 3:{
                    if(!v.location)break; // built-ins
                    u32 loc=v.location-1;
                    if(loc>=16||type.kind<10){ok=false;break;}
                    if(fragment && p[3]==3){
                        ok=loc<2&&type.kind>=10&&type.kind<=14&&!(outputs&(1u<<loc));
                        if(ok){outputs|=1u<<loc;color=true;}
                    }
                    else{
                        u32 span=type.columns?type.columns:1;
                        if(span>16-loc){ok=false;break;}
                        for(u32 k=loc;k<loc+span&&ok;k++){
                            if(fragment)ok=varyings[k]==type.kind;
                            else if(p[3]==3)varyings[k]=type.kind;
                            else ok=inputs[k]==type.kind;
                        }
                    }
                    break;
                }
                case 6:case 7:break;
                case 9:ok=type.size && type.size<=128;break;
                default:ok=false;
                }
                break;
            }
            default:break;
            }
            i+=n;
        }
        free(ids);
        return ok && entry && (!fragment||color);
    }
    bool reflect(const Upload& u,u32 bytes){
        *this={};
        if(!u.valid(bytes))return false;
        Geometry g{};
        if(u.magic==ProgramMagic){
            memcpy(&g,u.data+(u.vsBytes+u.fsBytes)/4,sizeof g);
            for(u32 j=0;j<g.attributes;j++)inputs[g.attrs[j].location]=vertexType(g.attrs[j].format).kind;
            table={g.tableSet,g.tableBinding,0,false};length=g.tableCount;
            blocks=g.blocks;
            for(u32 i=0;i<blocks;i++)buffers[i]=g.buffers[i];
        }
        if(!stage(u.data,u.vsBytes/4,false)||!stage(u.data+u.vsBytes/4,u.fsBytes/4,true))return false;
        if(u.magic!=ProgramMagic){
            for(u32 i=0;i<count;i++)if(slots[i].input)return false;
            return !(outputs&2)&&count==u.count();
        }
        for(u32 i=0;i<blocks;i++)if(stages[i]&&sets<=buffers[i].set)sets=buffers[i].set+1;
        if((outputs&2)&&!g.dual)return false;
        if(count!=g.samples||bool(length)!=bool(table.stages))return false;
        if(length&&sets<=table.set)sets=table.set+1;
        for(u32 i=0;i<count;i++)
            if(slots[i].input!=(!g.images[i].w)||slots[i].set!=g.images[i].set||slots[i].binding!=g.images[i].binding)return false;
        return true;
    }
};
}
