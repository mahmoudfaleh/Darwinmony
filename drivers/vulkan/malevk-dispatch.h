#pragma once
#include "malevk.h"

namespace malevk {
// Explicit bootstrap for a single framebuffer and one built-in pipeline.
// These are private process-local tokens, never forwarded to Vulkan on Android.
struct Profile {
    VkCommandBuffer cmd;
    VkQueue queue;
    VkRenderPass pass;
    VkFramebuffer fb;
    VkPipeline pipeline;
    VkPipelineLayout layout;
    PFN_vkBeginCommandBuffer begin;
    PFN_vkCmdBeginRenderPass beginPass;
    PFN_vkCmdBindPipeline bind;
    PFN_vkCmdSetViewport viewport;
    PFN_vkCmdSetScissor scissor;
    PFN_vkCmdPushConstants push;
    PFN_vkCmdDraw draw;
    PFN_vkCmdEndRenderPass endPass;
    PFN_vkEndCommandBuffer end;
    PFN_vkQueueSubmit submit;
};
struct Context {
    void* loaderDispatch=nullptr;
    struct Queue { void* dispatch; Context* owner; } queue{nullptr,this};
    Recorder recorder;
    u32 constants[32]{};
    int socket=-1;
    u32 w=0,h=0;
    enum State { Idle, Recording, Inside, Closed, Executable } state=Idle;
    static Context& from(VkCommandBuffer c){return *reinterpret_cast<Context*>(c);}
    static VkResult VKAPI_CALL begin(VkCommandBuffer c,const VkCommandBufferBeginInfo* info){
        auto& x=from(c);
        if(!info || info->sType!=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO || info->pNext ||
           (info->flags&~VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT))return VK_ERROR_FEATURE_NOT_PRESENT;
        memset(x.constants,0,sizeof x.constants);
        x.state=Recording; x.recorder.bad=false;
        return VK_SUCCESS;
    }
    static void VKAPI_CALL beginPass(VkCommandBuffer c,const VkRenderPassBeginInfo* p,VkSubpassContents mode){
        auto& x=from(c);
        if(x.state!=Recording || x.recorder.bad || !p || p->pNext || p->sType!=VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO ||
           p->renderPass!=VkRenderPass(&x) || p->framebuffer!=VkFramebuffer(&x) ||
           p->clearValueCount!=1 || !p->pClearValues || mode!=VK_SUBPASS_CONTENTS_INLINE ||
           !validArea(p->renderArea.offset.x,p->renderArea.offset.y,p->renderArea.extent.width,
                      p->renderArea.extent.height,x.w,x.h)){x.recorder.bad=true;return;}
        x.recorder.begin(x.w,x.h,p->pClearValues->color);
        const auto& area=p->renderArea;
        if(area.extent.width!=x.w||area.extent.height!=x.h){
            auto d=x.recorder.b.ops[0].data;
            d[5]=area.offset.x;d[6]=area.offset.y;d[7]=area.extent.width;d[8]=area.extent.height;
        }
        x.state=Inside;
    }
    static void VKAPI_CALL bind(VkCommandBuffer c,VkPipelineBindPoint point,VkPipeline pipeline){
        auto& x=from(c);
        if(x.state!=Inside || point!=VK_PIPELINE_BIND_POINT_GRAPHICS || pipeline!=VkPipeline(&x))x.recorder.bad=true;
        else x.recorder.bind(1);
    }
    static void VKAPI_CALL viewport(VkCommandBuffer c,u32 first,u32 count,const VkViewport* vp){
        auto& x=from(c);
        if(x.state!=Inside||first||count!=1||!vp)x.recorder.bad=true;
        else x.recorder.viewport(*vp);
    }
    static void VKAPI_CALL scissor(VkCommandBuffer c,u32 first,u32 count,const VkRect2D* r){
        auto& x=from(c);
        if(x.state!=Inside||first||count!=1||!r)x.recorder.bad=true;
        else x.recorder.scissor(*r);
    }
    static void VKAPI_CALL push(VkCommandBuffer c,VkPipelineLayout layout,VkShaderStageFlags stages,u32 offset,u32 size,const void* data){
        auto& x=from(c);
        constexpr u32 supported=VK_SHADER_STAGE_VERTEX_BIT|VK_SHADER_STAGE_FRAGMENT_BIT;
        if(x.state!=Inside||layout!=VkPipelineLayout(&x)||!stages||(stages&~supported)||
           offset%4||!size||size%4||offset>=64||size>64-offset||!data){
            x.recorder.bad=true;return;
        }
        memcpy(x.constants+offset/4,data,size);
        x.recorder.emit(Push,x.constants,sizeof(PushData));
    }
    static void VKAPI_CALL draw(VkCommandBuffer c,u32 n,u32 instances,u32 first,u32 base){
        auto& x=from(c);
        if(x.state!=Inside)x.recorder.bad=true;
        else x.recorder.draw(n,instances,first,base);
    }
    static void VKAPI_CALL endPass(VkCommandBuffer c){
        auto& x=from(c);
        if(x.state!=Inside)x.recorder.bad=true;
        else x.state=Closed;
    }
    static VkResult VKAPI_CALL end(VkCommandBuffer c){
        auto& x=from(c);
        if(x.state!=Closed || x.recorder.end()!=VK_SUCCESS)return VK_ERROR_FEATURE_NOT_PRESENT;
        x.state=Executable;
        return VK_SUCCESS;
    }
    static VkResult VKAPI_CALL submit(VkQueue q,u32 n,const VkSubmitInfo* p,VkFence fence){
        auto& x=*reinterpret_cast<Queue*>(q)->owner;
        if(x.state!=Executable||fence||n!=1||!p||p->sType!=VK_STRUCTURE_TYPE_SUBMIT_INFO||p->pNext||
           p->signalSemaphoreCount||p->waitSemaphoreCount||p->commandBufferCount!=1||
           !p->pCommandBuffers||p->pCommandBuffers[0]!=VkCommandBuffer(&x))return VK_ERROR_FEATURE_NOT_PRESENT;
        return x.recorder.submit(x.socket);
    }
    Profile profile(){
        return {VkCommandBuffer(this),VkQueue(&queue),VkRenderPass(this),VkFramebuffer(this),
                VkPipeline(this),VkPipelineLayout(this),begin,beginPass,bind,viewport,scissor,push,draw,endPass,end,submit};
    }
};
}
