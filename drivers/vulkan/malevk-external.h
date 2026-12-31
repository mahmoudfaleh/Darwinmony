// HarmonyOS guest imports. Only the duplicated buffer fd is sent to Android.
// Retain a native reference until the VkDeviceMemory is freed.
struct NativeAPI {
    using Ref=int(*)(OH_NativeBuffer*);
    using Handle=BufferHandle*(*)(const OH_NativeBuffer*);
    Ref retain{},release{};
    Handle handle{};
    void* lib{};
    bool resolve(void* module){
        handle=(Handle)dlsym(module,"OH_NativeBuffer_GetBufferHandle");
        retain=(Ref)dlsym(module,"OH_NativeBuffer_Reference");
        release=(Ref)dlsym(module,"OH_NativeBuffer_Unreference");
        return handle&&retain&&release;
    }
    bool open(){
        if(resolve(RTLD_DEFAULT))return true;
        const char* names[]={"libnative_buffer.so","libsurface.z.so"};
        for(auto name:names){
            lib=dlopen(name,RTLD_NOW|RTLD_LOCAL);
            if(!lib)continue;
            if(resolve(lib))return true;
            dlclose(lib);lib=nullptr;
        }
        handle=nullptr;retain=release=nullptr;return false;
    }
    ~NativeAPI(){if(lib)dlclose(lib);}
};
struct NativeMemory {
    u64 token{};
    int fd=-1;
    u32 width{},height{},stride{};
    bool nv12{};
    VkFormat format{};
    void* mapping{};
    size_t length{};
    VkImage dedicated{};
    u32 targetUsage{};
    OH_NativeBuffer* buffer{};
    NativeAPI api;
    void reset(){
        if(mapping)munmap(mapping,length);
        mapping=nullptr;length=0;
        if(fd>=0)close(fd);
        if(buffer)api.release(buffer);
        buffer=nullptr;fd=-1;token=0;dedicated={};targetUsage=0;
    }
    ~NativeMemory(){reset();}
};
static VkFormat nativeFormat(int f){
    switch(f){
        // Format 24 is exposed as a converted, sampled-only RGBA view.
        case 24:
        case 11:case 12:return VK_FORMAT_R8G8B8A8_UNORM;
        case 19:case 20:return VK_FORMAT_B8G8R8A8_UNORM;
        default:return VK_FORMAT_UNDEFINED;
    }
}
static bool validHandle(const BufferHandle* h){
    if(!h||h->fd<0||nativeFormat(h->format)==VK_FORMAT_UNDEFINED||
       h->width<=0||h->width>16384||h->height<=0||h->height>16384||h->size<=0)return false;
    if(h->format==24){
        // gralloc.cc places interleaved UV after the even-height Y plane.
        u64 rows=(h->height+1)&~1;
        return h->stride>=((h->width+1)&~1)&&u64(h->stride)*(rows+rows/2)<=u64(h->size);
    }
    return h->stride>=4*h->width&&u64(h->stride)*h->height<=u64(h->size);
}
static VkDeviceSize allocationBytes(const BufferHandle* h){
    struct stat st{};
    if(!validHandle(h)||fstat(h->fd,&st)||st.st_size<h->size)return 0;
    return VkDeviceSize(st.st_size);
}
static VkResult nativeProperties(VkDevice,const OH_NativeBuffer* b,VkNativeBufferPropertiesOHOS* out){
    static bool logged;
    if(!__atomic_exchange_n(&logged,true,__ATOMIC_RELAXED))wsi::trace("native buffer properties called","");
    NativeAPI api;
    if(!b||!out||!api.open())return VK_ERROR_INVALID_EXTERNAL_HANDLE;
    auto h=api.handle(b);
    auto size=allocationBytes(h);
    if(!size){
#ifdef MALEVK_GUEST_LOG
        static u32 failures;
        if(h&&__atomic_fetch_add(&failures,1,__ATOMIC_RELAXED)<3){
            char detail[96];
            snprintf(detail,sizeof detail,"%ux%u_format%u_stride%u_size%u",unsigned(h->width),unsigned(h->height),
                unsigned(h->format),unsigned(h->stride),unsigned(h->size));
            wsi::trace("unsupported buffer",detail);
        }
#endif
        return VK_ERROR_INVALID_EXTERNAL_HANDLE;
    }
    out->allocationSize=size;out->memoryTypeBits=1;
    for(auto p=(VkBaseOutStructure*)out->pNext;p;p=p->pNext){
        if(p->sType!=VK_STRUCTURE_TYPE_NATIVE_BUFFER_FORMAT_PROPERTIES_OHOS)continue;
        auto f=(VkNativeBufferFormatPropertiesOHOS*)p;
        f->format=nativeFormat(h->format);f->externalFormat=0;
        f->formatFeatures=VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT|VK_FORMAT_FEATURE_TRANSFER_SRC_BIT|VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
        if(h->format==24)f->formatFeatures=VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
        if(h->format==12)f->formatFeatures|=VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT|VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT;
        f->samplerYcbcrConversionComponents={};
        f->suggestedYcbcrModel=VK_SAMPLER_YCBCR_MODEL_CONVERSION_RGB_IDENTITY;
        f->suggestedYcbcrRange=VK_SAMPLER_YCBCR_RANGE_ITU_FULL;
        f->suggestedXChromaOffset=f->suggestedYChromaOffset=VK_CHROMA_LOCATION_COSITED_EVEN;
    }
    return VK_SUCCESS;
}
