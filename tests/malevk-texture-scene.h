#pragma once
#include "../drivers/vulkan/malevk-loader.h"
#include "../protocol/malevk-texture.h"
#include "malevk-scene.h"
namespace malevk {
static const u32 textureVs[]={
#include "../native/malevk/texture.vert.inc"
};
static const u32 textureFs[]={
#include "../native/malevk/texture.frag.inc"
};
inline VkResult checker(Loader& l,u32 edge=64){
    VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    VkShaderModule v{},f{};
    VkDeviceMemory memory{};
    VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    ai.allocationSize=edge*edge*4+64;
    ci.codeSize=sizeof(textureVs);ci.pCode=textureVs;
    VkResult r=l.create(l.device,&ci,nullptr,&v);
    ci.codeSize=sizeof(textureFs);ci.pCode=textureFs;
    if(!r)r=l.create(l.device,&ci,nullptr,&f);
    if(!r)r=l.allocate(l.device,&ai,nullptr,&memory);
    void* ptr=nullptr;
    if(!r)r=l.map(l.device,memory,64,VK_WHOLE_SIZE,0,&ptr);
    if(!r){
        for(u32 y=0;y<edge;y++)for(u32 x=0;x<edge;x++){
            auto dst=(unsigned char*)ptr+4*(y*edge+x);
            dst[0]=dst[1]=dst[2]=((x/4)^(y/4))&1?64:255;
            dst[3]=255;
        }
        l.unmap(l.device,memory);
        r=l.upload(l.device,v,f,memory,64,edge,edge);
    }
    // The driver must retain the uploaded bytes after guest cleanup.
    l.freeMemory(l.device,memory,nullptr);
    l.destroy(l.device,v,nullptr);
    l.destroy(l.device,f,nullptr);
    return r;
}
}
