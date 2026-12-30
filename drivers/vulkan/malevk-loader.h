#pragma once
#include "malevk-dispatch.h"
#include <dlfcn.h>

namespace malevk {
struct Loader {
    using Start=VkResult(*)(int,int,u32,u32,Profile*);
    using Close=void(*)(Profile*);
    using UploadFn=VkResult(VKAPI_PTR*)(VkDevice,VkShaderModule,VkShaderModule,VkDeviceMemory,u32,u32,u32);
    void* lib{};
    Close close{};
    Profile p{};
    VkDevice device{};
    PFN_vkGetDeviceProcAddr get{};
    PFN_vkAllocateMemory allocate{};
    PFN_vkMapMemory map{};
    PFN_vkUnmapMemory unmap{};
    PFN_vkFreeMemory freeMemory{};
    PFN_vkCreateShaderModule create{};
    PFN_vkDestroyShaderModule destroy{};
    UploadFn upload{};
    Loader()=default;
    Loader(const Loader&)=delete;
    Loader& operator=(const Loader&)=delete;
    ~Loader(){
        if(close && p.cmd)close(&p);
        if(lib)dlclose(lib);
    }
    VkResult open(int target,u32 w,u32 h,int endpoint=-1,const char* path="libmalevk.so"){
        if(lib)return VK_ERROR_INITIALIZATION_FAILED;
        lib=dlopen(path,RTLD_LOCAL|RTLD_NOW);
        if(!lib)return VK_ERROR_INCOMPATIBLE_DRIVER;
        auto start=(Start)dlsym(lib,"malevkOpenEndpoint");
        close=(Close)dlsym(lib,"malevkClose");
        get=(PFN_vkGetDeviceProcAddr)dlsym(lib,"vkGetDeviceProcAddr");
        if(!start||!close||!get)return VK_ERROR_INCOMPATIBLE_DRIVER;
        if(auto r=start(target,endpoint,w,h,&p))return r;
        device=VkDevice(p.cmd);
#define LOAD(field,symbol) field=(decltype(field))get(device,#symbol); if(!field)return VK_ERROR_INCOMPATIBLE_DRIVER
        LOAD(allocate,vkAllocateMemory);
        LOAD(map,vkMapMemory);
        LOAD(unmap,vkUnmapMemory);
        LOAD(freeMemory,vkFreeMemory);
        LOAD(create,vkCreateShaderModule);
        LOAD(destroy,vkDestroyShaderModule);
        LOAD(upload,malevkUploadTexture);
        LOAD(p.begin,vkBeginCommandBuffer);
        LOAD(p.beginPass,vkCmdBeginRenderPass);
        LOAD(p.bind,vkCmdBindPipeline);
        LOAD(p.viewport,vkCmdSetViewport);
        LOAD(p.scissor,vkCmdSetScissor);
        LOAD(p.push,vkCmdPushConstants);
        LOAD(p.draw,vkCmdDraw);
        LOAD(p.endPass,vkCmdEndRenderPass);
        LOAD(p.end,vkEndCommandBuffer);
        LOAD(p.submit,vkQueueSubmit);
#undef LOAD
        return VK_SUCCESS;
    }
};
}
