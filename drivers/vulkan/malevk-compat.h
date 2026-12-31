// The bridge compiles on Android after it knows the target. A guest cache
// therefore contains only its Vulkan identity header, never host handles.
static VkResult cacheCreate(VkDevice,const VkPipelineCacheCreateInfo* ci,const VkAllocationCallbacks* cb,VkPipelineCache* out){
    if(!ci||!out||cb||ci->pNext||ci->flags)return VK_ERROR_FEATURE_NOT_PRESENT;
    *out=VkPipelineCache(new u32(0));
    return *out?VK_SUCCESS:VK_ERROR_OUT_OF_HOST_MEMORY;
}
static void cacheDestroy(VkDevice,VkPipelineCache cache,const VkAllocationCallbacks*){delete (u32*)cache;}
static VkResult cacheData(VkDevice,VkPipelineCache,size_t* n,void* data){
    VkPipelineCacheHeaderVersionOne header{};
    header.headerSize=sizeof header;header.headerVersion=VK_PIPELINE_CACHE_HEADER_VERSION_ONE;
    if(data&&*n<sizeof header){*n=0;return VK_INCOMPLETE;}
    if(data)memcpy(data,&header,sizeof header);
    *n=sizeof header;return VK_SUCCESS;
}
static VkResult cacheMerge(VkDevice,VkPipelineCache,u32,const VkPipelineCache*){return VK_SUCCESS;}
// Mapped memory is coherent. Validate ranges without an extra staging copy.
static VkResult mappedRanges(VkDevice d,u32 n,const VkMappedMemoryRange* ranges){
    auto g=guest(d);
    for(u32 i=0;i<n;i++){
        auto& r=ranges[i];auto m=g->find(g->memory,u64(r.memory));
        if(!m||!m->mapped||r.offset>=m->size||(r.size!=VK_WHOLE_SIZE&&r.size>m->size-r.offset))
            return VK_ERROR_MEMORY_MAP_FAILED;
    }
    return VK_SUCCESS;
}
// Acknowledged submissions have finished. Image upload and presentation
// transitions are performed by the host. No ownership transfer between queues.
static void barrier(VkCommandBuffer cmd,VkPipelineStageFlags,VkPipelineStageFlags,VkDependencyFlags flags,
                    u32,const VkMemoryBarrier*,u32 nb,const VkBufferMemoryBarrier* buffers,
                    u32 ni,const VkImageMemoryBarrier* images){
    auto& x=Context::from(cmd);
    // Input-attachment dependencies are emitted before each feedback draw by replay.
    if((x.state==Context::Inside&&(!(flags&VK_DEPENDENCY_BY_REGION_BIT)||nb))||
       flags&~VK_DEPENDENCY_BY_REGION_BIT)x.recorder.bad=true;
    for(u32 i=0;i<nb;i++)if(buffers[i].srcQueueFamilyIndex!=buffers[i].dstQueueFamilyIndex)x.recorder.bad=true;
    // OHOS acquires window images from an external queue and releases them
    // after drawing. Replay performs the actual hardware ownership barriers.
    auto external=[](u32 q){return q==VK_QUEUE_FAMILY_EXTERNAL||q==VK_QUEUE_FAMILY_FOREIGN_EXT;};
    for(u32 i=0;i<ni;i++){
        auto& image=images[i];
        if((x.state==Context::Inside&&image.oldLayout!=image.newLayout)||
           (image.srcQueueFamilyIndex!=image.dstQueueFamilyIndex&&
            !(x.state!=Context::Inside&&((!image.srcQueueFamilyIndex&&external(image.dstQueueFamilyIndex))||
               (!image.dstQueueFamilyIndex&&external(image.srcQueueFamilyIndex)))))||
           image.subresourceRange.aspectMask!=VK_IMAGE_ASPECT_COLOR_BIT){
            rejected(23,"image_barrier");x.recorder.bad=true;
        }
    }
}
