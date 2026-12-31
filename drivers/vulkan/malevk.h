#pragma once
#include "../../protocol/malevk.h"
#include <vulkan/vulkan.h>
#include <sys/socket.h>
#include <errno.h>

// Guest encoder for the first graphics profile. Errors in void commands
// invalidate recording and surface at end, never silently drop a draw.
namespace malevk {
struct Recorder {
    Batch b{};
    bool bad=false;
    void begin(u32 w,u32 h,const VkClearColorValue& color){
        b.magic=Magic; b.width=w; b.height=h; b.count=0; bad=false;
        emit(Begin,&color,16);
    }
    void emit(Opcode code,const void* src=nullptr,u32 size=0){
        if(bad || b.count==MaxOps || size>64 || (size&&!src)){ bad=true; return; }
        Op& o=b.ops[b.count++];
        o={}; o.code=code;
        if(size)memcpy(o.data,src,size);
    }
    void bind(u32 id){ emit(Bind,&id,4); }
    void viewport(const VkViewport& v){
        float xywh[]={v.x,v.y,v.width,v.height};
        u32 data[4];
        for(unsigned i=0;i<4;i++){
            if(!(xywh[i]>=0 && xywh[i]<=16384) || float(u32(xywh[i]))!=xywh[i]){ bad=true; return; }
            data[i]=u32(xywh[i]);
        }
        if(v.minDepth!=0 || v.maxDepth!=1)bad=true;
        emit(Viewport,data,16);
    }
    void scissor(const VkRect2D& r){
        u32 data[]={u32(r.offset.x),u32(r.offset.y),r.extent.width,r.extent.height};
        if(r.offset.x<0||r.offset.y<0){bad=true;return;}
        for(u32 i=0;i<2;i++){
            u32 limit=i?b.height:b.width;
            if(data[i]>limit)data[i]=limit;
            if(data[i+2]>limit-data[i])data[i+2]=limit-data[i];
        }
        emit(Scissor,data,16);
    }
    void push(const PushData& p){ emit(Push,&p,sizeof p); }
    void draw(u32 vertices,u32 instances,u32 first,u32 base){
        u32 data[]={vertices,instances,first,base}; emit(Draw,data,16);
    }
    VkResult end(){
        emit(End);
        return !bad && valid(b,b.bytes(),b.width,b.height)?VK_SUCCESS:VK_ERROR_FEATURE_NOT_PRESENT;
    }
    VkResult submit(int socket){
        if(bad || !valid(b,b.bytes(),b.width,b.height))return VK_ERROR_FEATURE_NOT_PRESENT;
        ssize_t n;
        do n=send(socket,&b,b.bytes(),MSG_NOSIGNAL); while(n<0 && errno==EINTR);
        if(n!=b.bytes())return VK_ERROR_DEVICE_LOST;
        int32_t result;
        do n=recv(socket,&result,sizeof result,MSG_TRUNC); while(n<0 && errno==EINTR);
        return n==sizeof result?VkResult(result):VK_ERROR_DEVICE_LOST;
    }
};
}
