#pragma once
#include "malevk-dispatch.h"
#include <dlfcn.h>

namespace malevk {
struct Loader {
    using Output=VkResult(*)(VkDevice,int,int,u32,u32,Profile*);

    using UploadFn=VkResult(VKAPI_PTR*)(VkDevice,VkShaderModule,VkShaderModule,VkDeviceMemory,u32,u32,u32);
    void* lib{};
    VkInstance instance{};
    PFN_vkDestroyInstance close{};
    PFN_vkDestroyDevice destroyDevice{};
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
    VkResult (VKAPI_PTR *uploadImages)(VkDevice,VkShaderModule,VkShaderModule,u32,const VkImage*){};
    PFN_vkCreateImage createImage{};
    PFN_vkDestroyImage destroyImage{};
    PFN_vkBindImageMemory bindImage{};
    PFN_vkGetImageMemoryRequirements requirements{};
    PFN_vkGetImageSubresourceLayout subresource{};
    Loader()=default;
    Loader(const Loader&)=delete;
    Loader& operator=(const Loader&)=delete;
    ~Loader(){
        if(destroyDevice && device)destroyDevice(device,nullptr);
        if(close && instance)close(instance,nullptr);
        if(lib)dlclose(lib);
    }
    VkResult open(int target,u32 w,u32 h,int endpoint=-1,const char* path="libmalevk.so"){
        if(auto r=discover(path))return r;
        return presentTo(target,w,h,endpoint);
    }
    VkResult presentTo(int target,u32 w,u32 h,int endpoint=-1){
        if(!device||p.cmd)return VK_ERROR_INITIALIZATION_FAILED;
        auto output=(Output)get(device,"malevkOutput");
        if(!output)return VK_ERROR_INCOMPATIBLE_DRIVER;
        Profile handles{};
        if(auto r=output(device,target,endpoint,w,h,&handles))return r;
        p.cmd=handles.cmd; p.queue=handles.queue; p.pass=handles.pass;
        p.fb=handles.fb;p.pipeline=handles.pipeline;p.layout=handles.layout;
        return VK_SUCCESS;
    }
    VkResult discover(const char* path="libmalevk.so"){
        if(lib)return VK_ERROR_INITIALIZATION_FAILED;
        lib=dlopen(path,RTLD_LOCAL|RTLD_NOW);
        if(!lib)return VK_ERROR_INCOMPATIBLE_DRIVER;
        auto negotiate=(VkResult(*)(u32*))dlsym(lib,"vk_icdNegotiateLoaderICDInterfaceVersion");
        auto resolve=(PFN_vkGetInstanceProcAddr)dlsym(lib,"vk_icdGetInstanceProcAddr");
        u32 version=5;
        if(!negotiate||!resolve||negotiate(&version)||version!=5)return VK_ERROR_INCOMPATIBLE_DRIVER;
        auto make=(PFN_vkCreateInstance)resolve(nullptr,"vkCreateInstance");
        VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        if(!make)return VK_ERROR_INCOMPATIBLE_DRIVER;
        if(auto r=make(&ci,nullptr,&instance))return r;
        close=(PFN_vkDestroyInstance)resolve(instance,"vkDestroyInstance");

        auto enumerate=(PFN_vkEnumeratePhysicalDevices)resolve(instance,"vkEnumeratePhysicalDevices");
        auto createDevice=(PFN_vkCreateDevice)resolve(instance,"vkCreateDevice");
        get=(PFN_vkGetDeviceProcAddr)resolve(instance,"vkGetDeviceProcAddr");
        if(!close||!enumerate||!createDevice||!get)return VK_ERROR_INCOMPATIBLE_DRIVER;

        u32 count=1;
        VkPhysicalDevice physical{};
        if(enumerate(instance,&count,&physical)||count!=1)return VK_ERROR_INITIALIZATION_FAILED;
        float priority=1;
        VkDeviceQueueCreateInfo queue{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,nullptr,0,0,1,&priority};
        VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
        dc.queueCreateInfoCount=1;dc.pQueueCreateInfos=&queue;
        if(auto r=createDevice(physical,&dc,nullptr,&device))return r;
#define LOAD(field,symbol) field=(decltype(field))get(device,#symbol); if(!field)return VK_ERROR_INCOMPATIBLE_DRIVER
        LOAD(destroyDevice,vkDestroyDevice);

        LOAD(createImage,vkCreateImage);
        LOAD(destroyImage,vkDestroyImage);
        LOAD(bindImage,vkBindImageMemory);
        LOAD(requirements,vkGetImageMemoryRequirements);
        LOAD(subresource,vkGetImageSubresourceLayout);
        LOAD(uploadImages,malevkUploadImages);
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
