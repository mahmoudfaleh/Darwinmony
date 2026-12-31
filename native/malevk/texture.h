#pragma once
#include "malevk-texture.h"
namespace malevk {
struct Texture {
    VkDevice dev{};
    VkImage image{};
    VkImageView view{};
    VkBuffer staging{};
    VkDeviceMemory pixels{},host{};
    VkSampler sampler{};
    VkDescriptorSetLayout layouts[4]{};
    u32 setCount{};
    VkDescriptorPool pool{};
    VkDescriptorSet sets[4]{};
    u32 w{},h{};
    bool pending=false;
    void release(){
        if(!dev)return;
        vkDestroyDescriptorPool(dev,pool,nullptr);
        for(auto l:layouts)vkDestroyDescriptorSetLayout(dev,l,nullptr);
        vkDestroySampler(dev,sampler,nullptr);
        vkDestroyImageView(dev,view,nullptr);
        vkDestroyImage(dev,image,nullptr);
        vkDestroyBuffer(dev,staging,nullptr);
        vkFreeMemory(dev,pixels,nullptr);
        vkFreeMemory(dev,host,nullptr);
        *this={};
    }
    VkResult allocate(const VkPhysicalDeviceMemoryProperties& mp,VkMemoryRequirements req,
                      VkMemoryPropertyFlags flags,VkDeviceMemory* out){
        for(u32 i=0;i<mp.memoryTypeCount;i++){
            if(!(req.memoryTypeBits&(1u<<i)) || (mp.memoryTypes[i].propertyFlags&flags)!=flags ||
                (mp.memoryTypes[i].propertyFlags&(VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT|VK_MEMORY_PROPERTY_PROTECTED_BIT)))continue;
            VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,nullptr,req.size,i};
            return vkAllocateMemory(dev,&ai,nullptr,out);
        }
        return VK_ERROR_FEATURE_NOT_PRESENT;
    }
    VkResult init(VkDevice d,const VkPhysicalDeviceMemoryProperties& mp,const Upload& u,u32 index,const Geometry& geo,const u32* entry=nullptr){
        dev=d; w=u.width; h=u.height;
        auto src=u.data+(u.vsBytes+u.fsBytes)/4;
        if(entry){
            src=entry;w=geo.table[index].w;h=geo.table[index].h;
        }else if(u.magic==ProgramMagic){
            src+=(sizeof(geo)+geo.vertices+geo.indices)/4;
            for(u32 i=0;i<index;i++)src+=geo.images[i].w*geo.images[i].h;
            w=geo.images[index].w;h=geo.images[index].h;
        }else src+=index*w*h;
        VkBufferCreateInfo bc{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bc.size=w*h*4; bc.usage=VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
        CHECK(vkCreateBuffer(dev,&bc,nullptr,&staging));
        VkMemoryRequirements req;
        vkGetBufferMemoryRequirements(dev,staging,&req);
        CHECK(allocate(mp,req,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,&host));
        CHECK(vkBindBufferMemory(dev,staging,host,0));
        void* dst;
        CHECK(vkMapMemory(dev,host,0,VK_WHOLE_SIZE,0,&dst));
        memcpy(dst,src,bc.size);
        VkMappedMemoryRange range{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,nullptr,host,0,VK_WHOLE_SIZE};
        VkResult flush=vkFlushMappedMemoryRanges(dev,1,&range);
        vkUnmapMemory(dev,host);
        if(flush)return flush;
        VkImageCreateInfo im{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        im.imageType=VK_IMAGE_TYPE_2D; im.extent={w,h,1}; im.format=VK_FORMAT_R8G8B8A8_UNORM;
        im.samples=VK_SAMPLE_COUNT_1_BIT; im.arrayLayers=im.mipLevels=1;
        im.usage=VK_IMAGE_USAGE_TRANSFER_DST_BIT|VK_IMAGE_USAGE_SAMPLED_BIT;
        CHECK(vkCreateImage(dev,&im,nullptr,&image));
        vkGetImageMemoryRequirements(dev,image,&req);
        CHECK(allocate(mp,req,0,&pixels));
        CHECK(vkBindImageMemory(dev,image,pixels,0));
        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image=image; vi.viewType=VK_IMAGE_VIEW_TYPE_2D; vi.format=im.format;
        vi.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
        CHECK(vkCreateImageView(dev,&vi,nullptr,&view));
        VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        si.addressModeU=si.addressModeV=si.addressModeW=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        if(u.magic==ProgramMagic){
            u32 mode=entry?geo.table[index].sampler:geo.images[index].sampler;
            si.magFilter=VkFilter(mode&1);si.minFilter=VkFilter((mode>>1)&1);
            si.addressModeU=VkSamplerAddressMode((mode>>2)&3);
            si.addressModeV=VkSamplerAddressMode((mode>>4)&3);
            si.mipmapMode=VkSamplerMipmapMode((mode>>6)&1);
            si.borderColor=VkBorderColor((mode>>7)*2);
        }
        CHECK(vkCreateSampler(dev,&si,nullptr,&sampler));
        pending=true;
        return VK_SUCCESS;
    }
    VkResult descriptors(Texture* textures,const ShaderLayout& spec,VkImageView target,const VkDescriptorBufferInfo* ranges,Texture* array,bool large){
        setCount=spec.sets;
        constexpr auto sampled=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        constexpr auto input=VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT;
        for(u32 set=0;set<setCount;set++){
            VkDescriptorSetLayoutBinding bindings[MaxBindings+1]{};
            u32 n=0;
            for(u32 i=0;i<spec.count;i++){
                auto& s=spec.slots[i];
                if(s.set==set)bindings[n++]={s.binding,s.input?input:sampled,1,s.stages,nullptr};
            }
            for(u32 i=0;i<spec.blocks;i++){
                auto b=spec.buffers[i];
                if(b.set==set&&spec.stages[i])bindings[n++]={b.binding,VkDescriptorType(b.type),1,spec.stages[i],nullptr};
            }
            bool hasArray=spec.length&&spec.table.set==set;
            if(hasArray)bindings[n++]={spec.table.binding,sampled,spec.length,spec.table.stages,nullptr};
            VkDescriptorSetLayoutCreateInfo lc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,nullptr,0,n,bindings};
            VkDescriptorBindingFlags flags[MaxBindings+1]{};
            VkDescriptorSetLayoutBindingFlagsCreateInfo indexing{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO,nullptr,n,flags};
            if(hasArray&&large){
                flags[n-1]=VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT;
                lc.flags=VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT;
                lc.pNext=&indexing;
            }
            CHECK(vkCreateDescriptorSetLayout(dev,&lc,nullptr,&layouts[set]));
        }
        VkDescriptorPoolSize sizes[]={{sampled,MaxSamples+spec.length},{input,MaxSamples},
            {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,MaxBlocks},{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,MaxBlocks}};
        VkDescriptorPoolCreateInfo pc{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,nullptr,0,setCount,4,sizes};
        if(large)pc.flags=VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT;
        CHECK(vkCreateDescriptorPool(dev,&pc,nullptr,&pool));
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,nullptr,pool,setCount,layouts};
        CHECK(vkAllocateDescriptorSets(dev,&ai,sets));
        for(u32 i=0;i<spec.blocks;i++)if(spec.stages[i]){
            auto b=spec.buffers[i];
            VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,nullptr,sets[b.set],b.binding,
                0,1,VkDescriptorType(b.type),nullptr,&ranges[i]};
            vkUpdateDescriptorSets(dev,1,&write,0,nullptr);
        }
        for(u32 i=0;i<spec.count;i++){
            auto& s=spec.slots[i];
            VkDescriptorImageInfo info{textures[i].sampler,textures[i].view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            auto kind=s.input?input:sampled;
            if(s.input)info={VK_NULL_HANDLE,target,VK_IMAGE_LAYOUT_GENERAL};
            VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,nullptr,sets[s.set],s.binding,0,1,kind,&info};
            vkUpdateDescriptorSets(dev,1,&write,0,nullptr);
        }
        if(spec.length){
            // Fully populate the host binding even on devices without partiallyBound.
            u32 fallback=0;
            while(fallback<spec.length&&!array[fallback].view)fallback++;
            if(fallback==spec.length)return VK_ERROR_FEATURE_NOT_PRESENT;
            VkDescriptorImageInfo infos[MaxTable]{};
            for(u32 i=0;i<spec.length;i++){
                auto& t=array[i].view?array[i]:array[fallback];
                infos[i]={t.sampler,t.view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            }
            VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,nullptr,sets[spec.table.set],
                spec.table.binding,0,spec.length,sampled,infos};
            vkUpdateDescriptorSets(dev,1,&write,0,nullptr);
        }
        return VK_SUCCESS;
    }
    void transfer(VkCommandBuffer cmd){
        if(!pending)return;
        VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        b.srcQueueFamilyIndex=b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
        b.image=image; b.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
        b.newLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL; b.dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,1,&b);
        VkBufferImageCopy copy{};
        copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1}; copy.imageExtent={w,h,1};
        vkCmdCopyBufferToImage(cmd,staging,image,b.newLayout,1,&copy);
        b.oldLayout=b.newLayout; b.newLayout=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        b.srcAccessMask=b.dstAccessMask; b.dstAccessMask=VK_ACCESS_SHADER_READ_BIT;
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_VERTEX_SHADER_BIT|VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,0,0,nullptr,0,nullptr,1,&b);
        pending=false;
    }
};
}
