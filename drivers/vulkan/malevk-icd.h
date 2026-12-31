#include <stddef.h>
// Opt-in virtual ICD. Instance and device lifetimes are independent of display buffers.
#include <vulkan/vk_icd.h>
namespace discovery {
struct Physical { VK_LOADER_DATA dispatch; u32 flags,limit; };
static void queryCaps(Physical& target,int s){
    if(s<0)return;
    timeval timeout{2,0};
    setsockopt(s,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof timeout);
    DMsg msg{};msg.type=D_MALEMONY_CAPS;
    if(d_send(s,msg,D_HEAD,nullptr,0)&&d_recv(s,msg,nullptr)&&msg.type==D_MALEMONY_CAPS&&msg.size>=2){
        target.flags=msg.n;
        target.limit=msg.size>malevk::MaxTable?malevk::MaxTable:u32(msg.size);
#ifdef MALEVK_GUEST_LOG
        char detail[64];
        snprintf(detail,sizeof detail,"slots%u_dynamic%u_nonuniform%u_runtime%u",target.limit,
            !!(target.flags&D_DYNAMIC),!!(target.flags&D_NONUNIFORM),!!(target.flags&D_RUNTIME));
        wsi::trace("host sampler capabilities",detail);
#endif
    }else wsi::trace("host sampler capability query unavailable");
    close(s);
}
struct Instance { VK_LOADER_DATA dispatch; Physical target; };
static VkResult VKAPI_CALL create(const VkInstanceCreateInfo* ci,const VkAllocationCallbacks* cb,VkInstance* out){
    wsi::trace("creating instance");
    if(!ci||!out||cb||ci->sType!=VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO)return VK_ERROR_INITIALIZATION_FAILED;
    if(!wsi::supported(wsi::instanceExt,ci->enabledExtensionCount,ci->ppEnabledExtensionNames))return VK_ERROR_EXTENSION_NOT_PRESENT;
    if(ci->enabledLayerCount)return VK_ERROR_LAYER_NOT_PRESENT;
    auto i=(Instance*)calloc(1,sizeof(Instance));
    if(!i)return VK_ERROR_OUT_OF_HOST_MEMORY;
    set_loader_magic_value(i);
    set_loader_magic_value(&i->target);
    queryCaps(i->target,d_connect());
    wsi::trace("instance created");
    *out=VkInstance(i);
    return VK_SUCCESS;
}
static void VKAPI_CALL destroy(VkInstance instance,const VkAllocationCallbacks*){
    free(instance);
}
static VkResult VKAPI_CALL devices(VkInstance instance,u32* n,VkPhysicalDevice* out){
    auto& target=((Instance*)instance)->target;

    if(out && !*n)return VK_INCOMPLETE;
    if(out)*out=VkPhysicalDevice(&target);
    *n=1;
    return VK_SUCCESS;
}
static VkResult VKAPI_CALL extensions(const char* layer,u32* n,VkExtensionProperties* out){
    if(layer)return VK_ERROR_LAYER_NOT_PRESENT;
    return wsi::list(n,out,wsi::instanceExt,sizeof(wsi::instanceExt)/sizeof(wsi::instanceExt[0]));
}
static VkResult VKAPI_CALL deviceExtensions(VkPhysicalDevice,const char* layer,u32* n,VkExtensionProperties* out){
    if(layer)return VK_ERROR_LAYER_NOT_PRESENT;
    return wsi::list(n,out,wsi::deviceExt,sizeof(wsi::deviceExt)/sizeof(wsi::deviceExt[0]));
}
static void VKAPI_CALL properties(VkPhysicalDevice handle,VkPhysicalDeviceProperties* out){
    *out={};out->apiVersion=VK_API_VERSION_1_0;
    out->deviceType=VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU;
    strcpy(out->deviceName,"Malemony display bridge");
    auto physical=(Physical*)handle;
    u32 capacity=physical&&physical->limit?physical->limit:2;
    out->limits.maxImageDimension2D=16384;
    out->limits.maxFramebufferWidth=16384;out->limits.maxFramebufferHeight=16384;
    out->limits.maxMemoryAllocationCount=HeapSlots;
    out->limits.maxPushConstantsSize=128;
    out->limits.maxPerStageDescriptorSamplers=capacity;
    out->limits.maxBoundDescriptorSets=4;
    auto& l=out->limits;
    // The bridge matches up to 16 vec4 locations between shader stages.
    l.maxVertexOutputComponents=l.maxFragmentInputComponents=64;
    l.maxDescriptorSetStorageBuffers=l.maxPerStageDescriptorStorageBuffers=malevk::MaxBlocks;
    l.maxDescriptorSetUniformBuffers=l.maxPerStageDescriptorUniformBuffers=malevk::MaxBlocks;
    l.maxDescriptorSetSamplers=l.maxPerStageDescriptorSampledImages=l.maxDescriptorSetSampledImages=capacity;
    l.maxPerStageResources=malevk::MaxBindings+capacity-2;
    l.maxStorageBufferRange=malevk::StorageBytes;l.maxUniformBufferRange=malevk::UniformBytes;
    l.maxPerStageDescriptorInputAttachments=l.maxDescriptorSetInputAttachments=1;
    l.maxVertexInputAttributes=malevk::MaxAttributes;l.maxVertexInputBindings=malevk::MaxStreams;
    l.maxVertexInputAttributeOffset=2040;l.maxVertexInputBindingStride=2048;
    l.maxDrawIndexedIndexValue=0x7ffffffe;
    l.maxColorAttachments=l.maxFragmentOutputAttachments=2;l.maxFramebufferLayers=1;
    l.framebufferColorSampleCounts=VK_SAMPLE_COUNT_1_BIT;
    l.maxViewports=1;l.maxViewportDimensions[0]=l.maxViewportDimensions[1]=16384;
    l.viewportBoundsRange[0]=-16384;l.viewportBoundsRange[1]=16384;l.lineWidthRange[0]=l.lineWidthRange[1]=1;
    l.minMemoryMapAlignment=alignof(max_align_t);l.nonCoherentAtomSize=1;
    l.minUniformBufferOffsetAlignment=l.minStorageBufferOffsetAlignment=16;
    l.minTexelBufferOffsetAlignment=16;
    l.optimalBufferCopyOffsetAlignment=l.optimalBufferCopyRowPitchAlignment=4;
    l.maxSamplerAllocationCount=4096;
    l.bufferImageGranularity=1;
}
static void VKAPI_CALL queues(VkPhysicalDevice,u32* n,VkQueueFamilyProperties* out){
    if(out && !*n)return;
    if(out)*out={VK_QUEUE_GRAPHICS_BIT,1,0,{1,1,1}};
    *n=1;
}
static void VKAPI_CALL memory(VkPhysicalDevice,VkPhysicalDeviceMemoryProperties* p){
    *p={};p->memoryTypeCount=p->memoryHeapCount=1;
    p->memoryTypes[0]={VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT|VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT|VK_MEMORY_PROPERTY_HOST_CACHED_BIT,0};
    p->memoryHeaps[0]={HeapBytes,VK_MEMORY_HEAP_DEVICE_LOCAL_BIT};
}
static void VKAPI_CALL features(VkPhysicalDevice d,VkPhysicalDeviceFeatures* p){
    *p={};
    p->independentBlend=d&&(((Physical*)d)->flags&D_INDEPENDENT_BLEND);
    p->shaderSampledImageArrayDynamicIndexing=d&&(((Physical*)d)->flags&D_DYNAMIC);
}
static void indexingFeatures(VkPhysicalDevice d,VkPhysicalDeviceDescriptorIndexingFeatures& p){
    auto flags=d?((Physical*)d)->flags:0;
    p.shaderSampledImageArrayNonUniformIndexing=!!(flags&D_NONUNIFORM);
    p.runtimeDescriptorArray=!!(flags&D_RUNTIME);
    p.descriptorBindingPartiallyBound=p.descriptorBindingVariableDescriptorCount=1;
    p.descriptorBindingSampledImageUpdateAfterBind=p.descriptorBindingUpdateUnusedWhilePending=1;
    p.descriptorBindingStorageBufferUpdateAfterBind=p.descriptorBindingUniformBufferUpdateAfterBind=1;
}
static bool coreSupported(VkPhysicalDevice d,VkPhysicalDeviceFeatures requested){
    VkPhysicalDeviceFeatures allowed{};
    features(d,&allowed);
    if(allowed.independentBlend)requested.independentBlend=0;
    if(allowed.shaderSampledImageArrayDynamicIndexing)requested.shaderSampledImageArrayDynamicIndexing=0;
    VkPhysicalDeviceFeatures zero{};
    return !memcmp(&requested,&zero,sizeof zero);
}
static void VKAPI_CALL formats(VkPhysicalDevice,VkFormat format,VkFormatProperties* p){
    *p={};
    if(malevk::vertexType(format).bytes)p->bufferFeatures=VK_FORMAT_FEATURE_VERTEX_BUFFER_BIT;
    if(wsi::storageFormat(format)){
        p->linearTilingFeatures=VK_FORMAT_FEATURE_BLIT_SRC_BIT|VK_FORMAT_FEATURE_BLIT_DST_BIT|VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT|VK_FORMAT_FEATURE_TRANSFER_SRC_BIT|VK_FORMAT_FEATURE_TRANSFER_DST_BIT|VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
        p->optimalTilingFeatures=p->linearTilingFeatures|VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT|VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT;
    }
}
static VkResult VKAPI_CALL image(VkPhysicalDevice,VkFormat f,VkImageType t,VkImageTiling tiling,
        VkImageUsageFlags usage,VkImageCreateFlags flags,VkImageFormatProperties* p){
    if(f==VK_FORMAT_R8G8B8A8_UNORM&&t==VK_IMAGE_TYPE_2D&&tiling==VK_IMAGE_TILING_OPTIMAL&&
       usage==VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT&&!flags){
        *p={{16384,16384,1},1,1,VK_SAMPLE_COUNT_1_BIT,1ull<<30};
        return VK_SUCCESS;
    }
    if(!wsi::storageFormat(f)||t!=VK_IMAGE_TYPE_2D||(tiling!=VK_IMAGE_TILING_LINEAR&&tiling!=VK_IMAGE_TILING_OPTIMAL)||
       !wsi::validUsage(usage)||flags||
       ((usage&VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT)&&(tiling!=VK_IMAGE_TILING_OPTIMAL||!wsi::colorUsage(usage))))return VK_ERROR_FORMAT_NOT_SUPPORTED;
    u32 limit=wsi::storageEdge(tiling,usage);
    *p={{limit,limit,1},1,1,VK_SAMPLE_COUNT_1_BIT,limit*limit*4};
    return VK_SUCCESS;
}
static void VKAPI_CALL sparse(VkPhysicalDevice,VkFormat,VkImageType,VkSampleCountFlagBits,VkImageUsageFlags,
        VkImageTiling,u32* n,VkSparseImageFormatProperties*){*n=0;}
// The firmware passes queried feature structures back unchanged. Limit reads
// and writes to the defined VkBool32 fields, leaving pNext and padding alone.
static size_t featureBytes(VkStructureType type){
    switch(type){
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES:
        return offsetof(VkPhysicalDeviceDescriptorIndexingFeatures,runtimeDescriptorArray)
             + sizeof(VkBool32)-sizeof(VkBaseInStructure);
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES:
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SAMPLER_YCBCR_CONVERSION_FEATURES:
    case VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROTECTED_MEMORY_FEATURES:
        return sizeof(VkBool32);
    default:return 0;
    }
}
static void features2(VkPhysicalDevice d,VkPhysicalDeviceFeatures2* p){
    features(d,&p->features);
    for(auto q=(VkBaseOutStructure*)p->pNext;q;q=q->pNext)
        if(q->sType==VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES)
            ((VkPhysicalDeviceTimelineSemaphoreFeatures*)q)->timelineSemaphore=VK_TRUE;
        else if(auto n=featureBytes(q->sType)){
            memset((u8*)q+sizeof(*q),0,n);
            if(q->sType==VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES)
                indexingFeatures(d,*(VkPhysicalDeviceDescriptorIndexingFeatures*)q);
        }
}
static void properties2(VkPhysicalDevice d,VkPhysicalDeviceProperties2* p){
    properties(d,&p->properties);
    for(auto q=(VkBaseOutStructure*)p->pNext;q;q=q->pNext){
        if(q->sType==VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_PROPERTIES)
            ((VkPhysicalDeviceTimelineSemaphoreProperties*)q)->maxTimelineSemaphoreValueDifference=UINT64_MAX;
        if(q->sType==VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_PROPERTIES){
            auto& v=*(VkPhysicalDeviceDescriptorIndexingProperties*)q;
            auto next=v.pNext;v={VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_PROPERTIES,next};
            v.maxUpdateAfterBindDescriptorsInAllPools=65536;
            v.maxPerStageDescriptorUpdateAfterBindSamplers=v.maxDescriptorSetUpdateAfterBindSamplers=
            v.maxPerStageDescriptorUpdateAfterBindSampledImages=v.maxDescriptorSetUpdateAfterBindSampledImages=p->properties.limits.maxDescriptorSetSamplers;
            v.maxPerStageDescriptorUpdateAfterBindStorageBuffers=v.maxDescriptorSetUpdateAfterBindStorageBuffers=
            v.maxPerStageDescriptorUpdateAfterBindUniformBuffers=v.maxDescriptorSetUpdateAfterBindUniformBuffers=malevk::MaxBlocks;
            v.maxPerStageUpdateAfterBindResources=p->properties.limits.maxPerStageResources;
        }
        if(q->sType==VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_3_PROPERTIES){
            auto props=(VkPhysicalDeviceMaintenance3Properties*)q;
            props->maxPerSetDescriptors=malevk::MaxBindings+wsi::TableLimit-1;
            props->maxMemoryAllocationSize=BlockBytes;
        }
    }
}
static void memory2(VkPhysicalDevice d,VkPhysicalDeviceMemoryProperties2* p){memory(d,&p->memoryProperties);}
static void formats2(VkPhysicalDevice d,VkFormat f,VkFormatProperties2* p){formats(d,f,&p->formatProperties);}
static void queues2(VkPhysicalDevice d,u32* n,VkQueueFamilyProperties2* p){queues(d,n,p&&*n?&p->queueFamilyProperties:nullptr);}
static VkResult image2(VkPhysicalDevice d,const VkPhysicalDeviceImageFormatInfo2* i,VkImageFormatProperties2* p){
    for(auto q=(VkBaseOutStructure*)p->pNext;q;q=q->pNext)
        if(q->sType==VK_STRUCTURE_TYPE_SAMPLER_YCBCR_CONVERSION_IMAGE_FORMAT_PROPERTIES)
            ((VkSamplerYcbcrConversionImageFormatProperties*)q)->combinedImageSamplerDescriptorCount=1;
    if(i->pNext){
        auto e=(const VkPhysicalDeviceExternalImageFormatInfo*)i->pNext;
        if(e->sType!=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO||e->pNext||
           e->handleType!=VK_EXTERNAL_MEMORY_HANDLE_TYPE_OH_NATIVE_BUFFER_BIT_OHOS||
           !(wsi::colorUsage(i->usage)||(wsi::sampleUsage(i->usage)&&i->format!=VK_FORMAT_R8_UNORM))||i->tiling!=VK_IMAGE_TILING_OPTIMAL)return VK_ERROR_FORMAT_NOT_SUPPORTED;
        for(auto q=(VkBaseOutStructure*)p->pNext;q;q=q->pNext){
            if(q->sType==VK_STRUCTURE_TYPE_EXTERNAL_IMAGE_FORMAT_PROPERTIES)
                ((VkExternalImageFormatProperties*)q)->externalMemoryProperties={
                    VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT|VK_EXTERNAL_MEMORY_FEATURE_DEDICATED_ONLY_BIT,0,e->handleType};
            if(q->sType==VK_STRUCTURE_TYPE_NATIVE_BUFFER_USAGE_OHOS)
                ((VkNativeBufferUsageOHOS*)q)->OHOSNativeBufferUsage=0x308;
        }
    }
    // Imported buffers do not use the guest heap.
    return image(d,i->format,i->type,i->tiling,i->pNext&&wsi::colorUsage(i->usage)?VkImageUsageFlags(VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT):i->usage,i->flags,&p->imageFormatProperties);
}
static void sparse2(VkPhysicalDevice,const VkPhysicalDeviceSparseImageFormatInfo2*,u32* n,VkSparseImageFormatProperties2*){*n=0;}
static VkResult VKAPI_CALL createDevice(VkPhysicalDevice handle,const VkDeviceCreateInfo* ci,
        const VkAllocationCallbacks* cb,VkDevice* out){
    wsi::trace("creating device");
    auto target=(Physical*)handle;
    if(!target||!out||!ci||ci->sType!=VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO||
       cb||(ci->flags&~0x80000000u)||ci->queueCreateInfoCount!=1||!ci->pQueueCreateInfos||
       ci->pQueueCreateInfos->queueFamilyIndex||ci->pQueueCreateInfos->queueCount!=1)
        return VK_ERROR_INITIALIZATION_FAILED;
    if(!wsi::supported(wsi::deviceExt,ci->enabledExtensionCount,ci->ppEnabledExtensionNames))return VK_ERROR_EXTENSION_NOT_PRESENT;
    VkPhysicalDeviceFeatures none{};
    if(ci->pEnabledFeatures&&!coreSupported(handle,*ci->pEnabledFeatures)){wsi::trace("error: unsupported core features");return VK_ERROR_FEATURE_NOT_PRESENT;}
    for(auto p=(const VkBaseInStructure*)ci->pNext;p;p=p->pNext){
        if(p->sType==VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO)continue;
        if(p->sType==VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2&&
           coreSupported(handle,((const VkPhysicalDeviceFeatures2*)p)->features))continue;
        if(p->sType==VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES){
            VkPhysicalDeviceDescriptorIndexingFeatures allowed{};
            indexingFeatures(handle,allowed);
            for(size_t i=sizeof(*p);i<sizeof(*p)+featureBytes(p->sType);i++)
                if(((const u8*)p)[i]&&!((const u8*)&allowed)[i])return VK_ERROR_FEATURE_NOT_PRESENT;
            continue;
        }
        // HarmonyOS 7 inserts a private hint between synchronization2 and YCbCr.
        // It is not a request for an advertised Vulkan feature.
        if(u32(p->sType)==0x7fffffda)continue;
        if(p->sType==VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES)continue;
        if(auto n=featureBytes(p->sType)){
            if(!memcmp((const u8*)p+sizeof(*p),&none,n))continue;
        }
        wsi::trace("error: unsupported device features");
        return VK_ERROR_FEATURE_NOT_PRESENT;
    }
    if(ci->pQueueCreateInfos->pNext||ci->pQueueCreateInfos->flags)return VK_ERROR_FEATURE_NOT_PRESENT;
    Guest* g=new Guest;
    if(!g)return VK_ERROR_OUT_OF_HOST_MEMORY;
    set_loader_magic_value(g);
    set_loader_magic_value(&g->context.queue);
    wsi::trace("device created");
    *out=VkDevice(g);
    return VK_SUCCESS;
}
}
EXPORT VKAPI_ATTR VkResult VKAPI_CALL vk_icdNegotiateLoaderICDInterfaceVersion(u32* version){
    if(!version||*version<2)return VK_ERROR_INCOMPATIBLE_DRIVER;
    if(*version>5)*version=5;
    return VK_SUCCESS;
}

EXPORT VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vk_icdGetInstanceProcAddr(VkInstance i,const char* name){
    if(!name)return nullptr;
#define PROC(n,fn) if(!strcmp(name,#n)){PFN_##n typed=fn;return (PFN_vkVoidFunction)typed;}
    PROC(vkGetInstanceProcAddr,vk_icdGetInstanceProcAddr)
    PROC(vkCreateInstance,discovery::create)
    PROC(vkEnumerateInstanceExtensionProperties,discovery::extensions)
    if(!i)return nullptr;
    PROC(vkCreateSurfaceOHOS,wsi::surface)
    PROC(vkCreateHeadlessSurfaceEXT,wsi::headless)
    PROC(vkDestroySurfaceKHR,wsi::destroySurface)
    PROC(vkGetPhysicalDeviceSurfaceSupportKHR,wsi::support)
    PROC(vkGetPhysicalDeviceSurfaceCapabilitiesKHR,wsi::caps)
    PROC(vkGetPhysicalDeviceSurfaceFormatsKHR,wsi::formats)
    PROC(vkGetPhysicalDeviceSurfacePresentModesKHR,wsi::modes)
    PROC(vkDestroyInstance,discovery::destroy)
    PROC(vkEnumeratePhysicalDevices,discovery::devices)
    PROC(vkGetPhysicalDeviceExternalSemaphoreProperties,wsi::semaphoreProperties)
    PROC(vkGetPhysicalDeviceExternalSemaphorePropertiesKHR,wsi::semaphoreProperties)
    PROC(vkGetPhysicalDeviceProperties2,discovery::properties2)
    PROC(vkGetPhysicalDeviceProperties2KHR,discovery::properties2)
    PROC(vkGetPhysicalDeviceFeatures2,discovery::features2)
    PROC(vkGetPhysicalDeviceFeatures2KHR,discovery::features2)
    PROC(vkGetPhysicalDeviceMemoryProperties2,discovery::memory2)
    PROC(vkGetPhysicalDeviceMemoryProperties2KHR,discovery::memory2)
    PROC(vkGetPhysicalDeviceFormatProperties2,discovery::formats2)
    PROC(vkGetPhysicalDeviceFormatProperties2KHR,discovery::formats2)
    PROC(vkGetPhysicalDeviceQueueFamilyProperties2,discovery::queues2)
    PROC(vkGetPhysicalDeviceQueueFamilyProperties2KHR,discovery::queues2)
    PROC(vkGetPhysicalDeviceImageFormatProperties2,discovery::image2)
    PROC(vkGetPhysicalDeviceImageFormatProperties2KHR,discovery::image2)
    PROC(vkGetPhysicalDeviceSparseImageFormatProperties2,discovery::sparse2)
    PROC(vkGetPhysicalDeviceSparseImageFormatProperties2KHR,discovery::sparse2)
    PROC(vkGetPhysicalDeviceProperties,discovery::properties)
    PROC(vkGetPhysicalDeviceFeatures,discovery::features)
    PROC(vkGetPhysicalDeviceFormatProperties,discovery::formats)
    PROC(vkGetPhysicalDeviceImageFormatProperties,discovery::image)
    PROC(vkGetPhysicalDeviceSparseImageFormatProperties,discovery::sparse)
    PROC(vkGetPhysicalDeviceQueueFamilyProperties,discovery::queues)
    PROC(vkGetPhysicalDeviceMemoryProperties,discovery::memory)
    PROC(vkEnumerateDeviceExtensionProperties,discovery::deviceExtensions)
    PROC(vkCreateDevice,discovery::createDevice)
    PROC(vkGetDeviceProcAddr,vkGetDeviceProcAddr)
#undef PROC

    return vkGetDeviceProcAddr(VkDevice(i),name);
}
EXPORT VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vk_icdGetPhysicalDeviceProcAddr(VkInstance i,const char* name){
    if(!name||strncmp(name,"vkGetPhysicalDevice",19))return nullptr;
    return vk_icdGetInstanceProcAddr(i,name);
}
