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
    u32 width{},height{};
    VkImage dedicated{};
    OH_NativeBuffer* buffer{};
    NativeAPI api;
    void reset(){
        if(fd>=0)close(fd);
        if(buffer)api.release(buffer);
        buffer=nullptr;fd=-1;token=0;dedicated={};
    }
    ~NativeMemory(){reset();}
};
static bool rgbaHandle(const BufferHandle* h){
    return h&&h->fd>=0&&h->format==12&&h->width>0&&h->width<=16384&&
        h->height>0&&h->height<=16384&&h->stride>=4*h->width&&h->size>0&&
        u64(h->stride)*h->height<=u64(h->size);
}
static VkDeviceSize allocationBytes(const BufferHandle* h){
    struct stat st{};
    if(!rgbaHandle(h)||fstat(h->fd,&st)||st.st_size<h->size)return 0;
    return VkDeviceSize(st.st_size);
}
static VkResult nativeProperties(VkDevice,const OH_NativeBuffer* b,VkNativeBufferPropertiesOHOS* out){
    static bool logged;
    if(!__atomic_exchange_n(&logged,true,__ATOMIC_RELAXED))wsi::trace("native buffer properties called","");
    NativeAPI api;
    if(!b||!out||!api.open())return VK_ERROR_INVALID_EXTERNAL_HANDLE;
    auto h=api.handle(b);
    auto size=allocationBytes(h);
    if(!size)return VK_ERROR_INVALID_EXTERNAL_HANDLE;
    out->allocationSize=size;out->memoryTypeBits=1;
    for(auto p=(VkBaseOutStructure*)out->pNext;p;p=p->pNext){
        if(p->sType!=VK_STRUCTURE_TYPE_NATIVE_BUFFER_FORMAT_PROPERTIES_OHOS)continue;
        auto f=(VkNativeBufferFormatPropertiesOHOS*)p;
        f->format=VK_FORMAT_R8G8B8A8_UNORM;f->externalFormat=0;
        f->formatFeatures=VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT|VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT;
        f->samplerYcbcrConversionComponents={};
        f->suggestedYcbcrModel=VK_SAMPLER_YCBCR_MODEL_CONVERSION_RGB_IDENTITY;
        f->suggestedYcbcrRange=VK_SAMPLER_YCBCR_RANGE_ITU_FULL;
        f->suggestedXChromaOffset=f->suggestedYChromaOffset=VK_CHROMA_LOCATION_COSITED_EVEN;
    }
    return VK_SUCCESS;
}
