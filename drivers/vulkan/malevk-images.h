// Linear RGBA8 staging images. The host snapshots bound ranges at upload.
static VkResult makeImage(VkDevice d,const VkImageCreateInfo* ci,const VkAllocationCallbacks* cb,VkImage* out){
    bool imported=false;
    if(ci&&ci->pNext&&out&&!cb){
        if(!wsi::sampleUsage(ci->usage))return wsi::nativeImage(ci,out);
        for(auto p=(const VkBaseInStructure*)ci->pNext;p;p=p->pNext){
            if(p->sType==VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO)
                imported=((const VkExternalMemoryImageCreateInfo*)p)->handleTypes==VK_EXTERNAL_MEMORY_HANDLE_TYPE_OH_NATIVE_BUFFER_BIT_OHOS;
            else if(p->sType!=VK_STRUCTURE_TYPE_EXTERNAL_FORMAT_OHOS||((const VkExternalFormatOHOS*)p)->externalFormat)
                return VK_ERROR_FORMAT_NOT_SUPPORTED;
        }
        if(!imported||ci->tiling!=VK_IMAGE_TILING_OPTIMAL||ci->format==VK_FORMAT_R8_UNORM)return VK_ERROR_FORMAT_NOT_SUPPORTED;
    }
    if(!ci||!out||cb||ci->flags||ci->sType!=VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO||
       ci->imageType!=VK_IMAGE_TYPE_2D||!wsi::storageFormat(ci->format)||
       ci->samples!=VK_SAMPLE_COUNT_1_BIT||ci->sharingMode!=VK_SHARING_MODE_EXCLUSIVE||
       ci->mipLevels!=1||ci->arrayLayers!=1||ci->extent.depth!=1||
       !ci->extent.width||!ci->extent.height||!ci->usage)return VK_ERROR_FORMAT_NOT_SUPPORTED;
    bool linear=ci->tiling==VK_IMAGE_TILING_LINEAR;
    u32 limit=wsi::storageEdge(ci->tiling,ci->usage);
    if((!linear&&ci->tiling!=VK_IMAGE_TILING_OPTIMAL)||
       (ci->initialLayout!=VK_IMAGE_LAYOUT_UNDEFINED&&(!linear||ci->initialLayout!=VK_IMAGE_LAYOUT_PREINITIALIZED))||
       ci->extent.width>limit||ci->extent.height>limit||
       !wsi::validUsage(ci->usage)||
       ((ci->usage&VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT)&&(linear||!wsi::colorUsage(ci->usage))))return VK_ERROR_FORMAT_NOT_SUPPORTED;
    auto g=guest(d);
    for(auto& i:g->images)if(!i.token){
        // DDGR may reuse a sampled texture as a framebuffer. Optimal
        // guest-backed images have the same packed backing in both roles.
        // Only widen internal capabilities for these local color formats.
        u32 usage=ci->usage;
        if(!linear&&!imported&&wsi::sampleUsage(usage))
            usage|=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT;
        i={++g->serial,0,0,ci->extent.width,ci->extent.height,usage,ci->format,imported};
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
    else if(handle){
        auto t=(wsi::Target*)handle;
        for(auto& m:guest(d)->imports)if(m.dedicated==handle)m.targetUsage=0;
        if(t->fd>=0)close(t->fd);
        delete t;
    }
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
        *out={0,i->bytes(),i->w*i->bpp(),0,0};
}
VkResult VKAPI_CALL bindImage(VkDevice d,VkImage handle,VkDeviceMemory mem,VkDeviceSize offset){
    auto g=guest(d);
    auto i=g->image(handle);
    if(!i&&handle){
        auto t=(wsi::Target*)handle;
        if(!t->external||offset||t->fd>=0)return VK_ERROR_INVALID_EXTERNAL_HANDLE;
        for(auto& m:g->imports)if(m.token&&m.token==u64(mem)){
            if(m.nv12||m.format!=VK_FORMAT_R8G8B8A8_UNORM||(m.dedicated&&m.dedicated!=handle)||t->w!=m.width||t->h!=m.height)
                return VK_ERROR_INVALID_EXTERNAL_HANDLE;
            t->fd=fcntl(m.fd,F_DUPFD_CLOEXEC,0);
            if(t->fd<0)return VK_ERROR_OUT_OF_HOST_MEMORY;
            t->acquired=true;m.dedicated=handle;m.targetUsage=t->usage;
            g->nativeViews[&m-g->imports]={u64(handle),m.token,0,m.width,m.height,t->usage,m.format,true,false};
            return VK_SUCCESS;
        }
        return VK_ERROR_INVALID_EXTERNAL_HANDLE;
    }
    if(i&&i->imported){
        for(auto& m:g->imports)if(m.token&&m.token==u64(mem)){
            if(offset||i->memory||m.mapping||(m.dedicated&&m.dedicated!=handle)||
               m.width!=i->w||m.height!=i->h||m.format!=i->format)return VK_ERROR_INVALID_EXTERNAL_HANDLE;
            int prot=PROT_READ|((!m.nv12&&i->usage&VK_IMAGE_USAGE_TRANSFER_DST_BIT)?PROT_WRITE:0);
            void* data=mmap(nullptr,m.length,prot,MAP_SHARED,m.fd,0);
            if(data==MAP_FAILED)return VK_ERROR_MEMORY_MAP_FAILED;
            i->nv12=m.nv12;m.mapping=data;m.dedicated=handle;i->memory=m.token;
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
    UploadStorage storage;
    if(!storage.data)return VK_ERROR_OUT_OF_HOST_MEMORY;
    auto& packet=*storage.data;
    packet.magic=count==2?DualMagic:TextureMagic;
    packet.vsBytes=v->size;packet.fsBytes=f->size;
    memcpy(packet.data,v->data,v->size);
    memcpy(packet.data+v->size/4,f->data,f->size);
    for(u32 j=0;j<count;j++){
        auto i=g->image(handles[j]);
        if(!i||i->format!=VK_FORMAT_R8G8B8A8_UNORM||i->w>MaxEdge||i->h>MaxEdge)return VK_ERROR_FEATURE_NOT_PRESENT;
        auto m=g->find(g->memory,i->memory);
        if(!m)return VK_ERROR_FEATURE_NOT_PRESENT;
        if(j&&(packet.width!=i->w||packet.height!=i->h))return VK_ERROR_FEATURE_NOT_PRESENT;
        packet.width=i->w;packet.height=i->h;
        memcpy(packet.data+(v->size+f->size+j*i->bytes())/4,(char*)m->data+i->offset,i->bytes());
    }
    return transmit(g,packet);
}
