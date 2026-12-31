// Both spellings share the same storage and validation as the Vulkan 1.0 calls.
static void dedicatedFlags(VkMemoryRequirements2* out,bool required){
    for(auto p=(VkBaseOutStructure*)out->pNext;p;p=p->pNext){
        if(p->sType!=VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS)continue;
        auto r=(VkMemoryDedicatedRequirements*)p;
        r->prefersDedicatedAllocation=r->requiresDedicatedAllocation=required;
    }
}
static void imageRequirements2(VkDevice d,const VkImageMemoryRequirementsInfo2* info,VkMemoryRequirements2* out){
    requirements(d,info->image,&out->memoryRequirements);
    auto i=guest(d)->image(info->image);
    dedicatedFlags(out,!i||i->imported);
}
static void bufferRequirements2(VkDevice d,const VkBufferMemoryRequirementsInfo2* info,VkMemoryRequirements2* out){
    wsi::bufferRequirements(d,info->buffer,&out->memoryRequirements);
    dedicatedFlags(out,false);
}
static void sparseRequirements2(VkDevice,const VkImageSparseMemoryRequirementsInfo2*,u32* count,VkSparseImageMemoryRequirements2*){
    *count=0;
}
static VkResult bindImages2(VkDevice d,u32 n,const VkBindImageMemoryInfo* infos){
    for(u32 i=0;i<n;i++){
        auto& b=infos[i];
        if(b.pNext)return VK_ERROR_FEATURE_NOT_PRESENT;
        auto r=bindImage(d,b.image,b.memory,b.memoryOffset);
        if(r)return r;
    }
    static bool logged;
    if(!__atomic_exchange_n(&logged,true,__ATOMIC_RELAXED))wsi::trace("image memory binding completed");
    return VK_SUCCESS;
}
static VkResult bindBuffers2(VkDevice d,u32 n,const VkBindBufferMemoryInfo* infos){
    for(u32 i=0;i<n;i++){
        auto& b=infos[i];
        if(b.pNext)return VK_ERROR_FEATURE_NOT_PRESENT;
        auto r=wsi::bindMemory(d,b.buffer,b.memory,b.memoryOffset);
        if(r)return r;
    }
    static bool logged;
    if(!__atomic_exchange_n(&logged,true,__ATOMIC_RELAXED))wsi::trace("buffer memory binding completed");
    return VK_SUCCESS;
}
