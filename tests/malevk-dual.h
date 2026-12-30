#pragma once
#include "malevk-texture-scene.h"
namespace malevk {
static const u32 dualFs[]={
#include "../native/malevk/dual.frag.inc"
};
static const u32 sparseVs[]={
#include "../native/malevk/sparse.vert.inc"
};
static const u32 sparseFs[]={
#include "../native/malevk/sparse.frag.inc"
};
struct Pair {
    Loader& l;
    VkImage images[2]{};
    VkDeviceMemory memory{};
    VkShaderModule vertex{},fragment{};
    ~Pair(){
        l.destroy(l.device,fragment,nullptr);
        l.destroy(l.device,vertex,nullptr);
        for(auto image:images)l.destroyImage(l.device,image,nullptr);
        l.freeMemory(l.device,memory,nullptr);
    }
    VkResult prepare(u32 edge=64,bool sparse=false){
        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ci.imageType=VK_IMAGE_TYPE_2D;ci.extent={edge,edge,1};ci.format=VK_FORMAT_R8G8B8A8_UNORM;
        ci.arrayLayers=ci.mipLevels=1;ci.samples=VK_SAMPLE_COUNT_1_BIT;
        ci.tiling=VK_IMAGE_TILING_LINEAR;ci.usage=VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        ci.initialLayout=VK_IMAGE_LAYOUT_PREINITIALIZED;
        for(auto& i:images)if(auto r=l.createImage(l.device,&ci,nullptr,&i))return r;
        VkMemoryRequirements req;
        l.requirements(l.device,images[0],&req);
        if(!req.alignment||!req.size||!(req.memoryTypeBits&1))return VK_ERROR_FEATURE_NOT_PRESENT;
        auto stride=(req.size+req.alignment-1)&~(req.alignment-1);
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,nullptr,2*stride,0};
        if(auto r=l.allocate(l.device,&ai,nullptr,&memory))return r;
        for(u32 i=0;i<2;i++){
            if(auto r=l.bindImage(l.device,images[i],memory,stride*i))return r;
            VkImageSubresource sub{VK_IMAGE_ASPECT_COLOR_BIT,0,0};
            VkSubresourceLayout layout;
            l.subresource(l.device,images[i],&sub,&layout);
            void* ptr;
            if(auto r=l.map(l.device,memory,stride*i,req.size,0,&ptr))return r;
            for(u32 y=0;y<edge;y++)for(u32 x=0;x<edge;x++){
                auto dst=(u8*)ptr+layout.offset+layout.rowPitch*y+x*4;
                bool dark=i?(y/4)%2:((x/4)^(y/4))%2;
                dst[0]=dst[1]=dst[2]=dark?64:255;dst[3]=255;
            }
            l.unmap(l.device,memory);
        }
        VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        sm.pCode=sparse?sparseVs:textureVs;sm.codeSize=sparse?sizeof(sparseVs):sizeof(textureVs);
        if(auto r=l.create(l.device,&sm,nullptr,&vertex))return r;
        sm.pCode=sparse?sparseFs:dualFs;sm.codeSize=sparse?sizeof(sparseFs):sizeof(dualFs);
        return l.create(l.device,&sm,nullptr,&fragment);
    }
    VkResult upload(){return l.uploadImages(l.device,vertex,fragment,2,images);}
};
inline VkResult dual(Loader& l,u32 edge=64,bool sparse=false){
    Pair pair{l};
    if(auto r=pair.prepare(edge,sparse))return r;
    return pair.upload();
}
}
