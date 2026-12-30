// Linear RGBA8 staging images. The host snapshots bound ranges at upload.
static VkResult makeImage(VkDevice d,const VkImageCreateInfo* ci,const VkAllocationCallbacks* cb,VkImage* out){
    if(ci&&ci->pNext&&out&&!cb)return wsi::nativeImage(ci,out);
    if(!ci||!out||cb||ci->pNext||ci->flags||ci->sType!=VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO||
       ci->imageType!=VK_IMAGE_TYPE_2D||ci->format!=VK_FORMAT_R8G8B8A8_UNORM||
       ci->samples!=VK_SAMPLE_COUNT_1_BIT||ci->sharingMode!=VK_SHARING_MODE_EXCLUSIVE||
       ci->mipLevels!=1||ci->arrayLayers!=1||ci->extent.depth!=1||
       !ci->extent.width||!ci->extent.height||!ci->usage)return VK_ERROR_FORMAT_NOT_SUPPORTED;
    bool linear=ci->tiling==VK_IMAGE_TILING_LINEAR;
    u32 limit=wsi::storageEdge(ci->tiling,ci->usage);
    if((!linear&&ci->tiling!=VK_IMAGE_TILING_OPTIMAL)||
       (ci->initialLayout!=VK_IMAGE_LAYOUT_UNDEFINED&&(!linear||ci->initialLayout!=VK_IMAGE_LAYOUT_PREINITIALIZED))||
       ci->extent.width>limit||ci->extent.height>limit||
       (ci->usage&~wsi::rgbaUsage)||
       ((ci->usage&VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT)&&(linear||!wsi::colorUsage(ci->usage))))return VK_ERROR_FORMAT_NOT_SUPPORTED;
    auto g=guest(d);
    for(auto& i:g->images)if(!i.token){
        i={++g->serial,0,0,ci->extent.width,ci->extent.height,ci->usage};
        *out=VkImage(i.token);
        return VK_SUCCESS;
    }
    return VK_ERROR_TOO_MANY_OBJECTS;
}
VkResult VKAPI_CALL createImage(VkDevice d,const VkImageCreateInfo* ci,const VkAllocationCallbacks* cb,VkImage* out){
    auto result=makeImage(d,ci,cb,out);
#ifdef MALEVK_GUEST_LOG
    static u32 counts[4];
    if(ci&&__atomic_fetch_add(&counts[(ci->pNext?2:0)+(result!=VK_SUCCESS)],1,__ATOMIC_RELAXED)<3){
        char detail[96];
        snprintf(detail,sizeof detail,"%ux%u_fmt%u_use%u_flags%u_mip%u_tile%u_next%u_cb%u_err%u",
            ci->extent.width,ci->extent.height,unsigned(ci->format),ci->usage,ci->flags,ci->mipLevels,
            unsigned(ci->tiling),ci->pNext?unsigned(((const VkBaseInStructure*)ci->pNext)->sType):0u,
            unsigned(cb!=nullptr),unsigned(-int(result)));
        wsi::trace("image",detail);
    }
#endif
    return result;
}
void VKAPI_CALL destroyImage(VkDevice d,VkImage handle,const VkAllocationCallbacks*){
    if(auto i=guest(d)->image(handle))*i={};
    else if(handle){auto t=(wsi::Target*)handle;if(t->fd>=0)close(t->fd);delete t;}
}
void VKAPI_CALL requirements(VkDevice d,VkImage handle,VkMemoryRequirements* r){
    *r={};
    if(auto i=guest(d)->image(handle))*r={i->bytes(),64,1};
    else if(handle){auto t=(wsi::Target*)handle;*r={u64(t->w)*t->h*4,64,1};}
}
void VKAPI_CALL subresource(VkDevice d,VkImage handle,const VkImageSubresource* sub,VkSubresourceLayout* out){
    *out={};
    auto i=guest(d)->image(handle);
    if(i&&sub&&sub->aspectMask==VK_IMAGE_ASPECT_COLOR_BIT&&!sub->mipLevel&&!sub->arrayLayer)
        *out={0,i->bytes(),i->w*4,0,0};
}
VkResult VKAPI_CALL bindImage(VkDevice d,VkImage handle,VkDeviceMemory mem,VkDeviceSize offset){
    auto g=guest(d);
    auto i=g->image(handle);
    if(!i&&handle){
        auto t=(wsi::Target*)handle;
        if(!t->external||offset||t->fd>=0)return VK_ERROR_INVALID_EXTERNAL_HANDLE;
        for(auto& m:g->imports)if(m.token&&m.token==u64(mem)){
            if((m.dedicated&&m.dedicated!=handle)||t->w!=m.width||t->h!=m.height)
                return VK_ERROR_INVALID_EXTERNAL_HANDLE;
            t->fd=fcntl(m.fd,F_DUPFD_CLOEXEC,0);
            if(t->fd<0)return VK_ERROR_OUT_OF_HOST_MEMORY;
            t->acquired=true;m.dedicated=handle;
            return VK_SUCCESS;
        }
        return VK_ERROR_INVALID_EXTERNAL_HANDLE;
    }
    auto m=g->find(g->memory,u64(mem));
    if(!i||!m||m->dedicatedBuffer||(m->dedicatedImage&&(m->dedicatedImage!=handle||offset))||i->memory||offset%64||offset>m->size||i->bytes()>m->size-offset)
        return VK_ERROR_INITIALIZATION_FAILED;
    for(auto& other:g->images)
        if(other.memory==m->token&&offset<other.offset+other.bytes()&&other.offset<offset+i->bytes())
            return VK_ERROR_INITIALIZATION_FAILED;
    i->memory=m->token; i->offset=u32(offset);
    return VK_SUCCESS;
}
VkResult VKAPI_CALL uploadImages(VkDevice d,VkShaderModule vs,VkShaderModule fs,u32 count,const VkImage* handles){
    if(!handles||!count||count>2)return VK_ERROR_FEATURE_NOT_PRESENT;
    auto g=guest(d);
    auto v=g->find(g->modules,u64(vs)),f=g->find(g->modules,u64(fs));
    if(!v||!f)return VK_ERROR_FEATURE_NOT_PRESENT;
    Upload packet;
    packet.magic=count==2?DualMagic:TextureMagic;
    packet.vsBytes=v->size;packet.fsBytes=f->size;
    memcpy(packet.data,v->data,v->size);
    memcpy(packet.data+v->size/4,f->data,f->size);
    for(u32 j=0;j<count;j++){
        auto i=g->image(handles[j]);
        if(!i||i->w>MaxEdge||i->h>MaxEdge)return VK_ERROR_FEATURE_NOT_PRESENT;
        auto m=g->find(g->memory,i->memory);
        if(!m)return VK_ERROR_FEATURE_NOT_PRESENT;
        if(j&&(packet.width!=i->w||packet.height!=i->h))return VK_ERROR_FEATURE_NOT_PRESENT;
        packet.width=i->w;packet.height=i->h;
        memcpy(packet.data+(v->size+f->size+j*i->bytes())/4,(char*)m->data+i->offset,i->bytes());
    }
    return transmit(g,packet);
}
