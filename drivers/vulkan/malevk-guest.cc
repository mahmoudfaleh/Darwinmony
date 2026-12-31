#define VK_USE_PLATFORM_OHOS
// Only the guest loader opens this DSO. It never substitutes the Android ICD.
#include "malevk-session.h"
#include <vulkan/vk_icd.h>
#include "malevk-dispatch.h"
#include "malevk-texture.h"

namespace wsi { static void trace(const char*,const char*); }

namespace {
using namespace malevk;
// Guest-local, CPU-coherent backing. Storage is allocated only on demand.
constexpr u32 HeapBytes=256u<<20, BlockBytes=128u<<20, HeapSlots=256;
struct Slot {
    u64 token=0;
    u32 size=0;
    void* data=nullptr;
    bool mapped=false;
    VkImage dedicatedImage{};
    VkBuffer dedicatedBuffer{};
    void reset(){free(data);*this={};}
};
#include "malevk-external.h"
struct Guest {
    Context context;
    NativeMemory imports[128];
    Session session;

    struct Image {
        u64 token,memory;
        u32 offset,w,h,usage;
        VkFormat format;
        bool imported,nv12;
        u32 bpp()const{return format==VK_FORMAT_R8_UNORM?1:4;}
        u32 bytes()const{return w*h*bpp();}
    } images[256]{};
    Image* image(VkImage h){
        for(auto& i:images)if(h&&i.token==u64(h))return &i;
        return nullptr;
    }
    // Keep the real native handle for direct single-target presentation.
    // A CPU view also lets it participate in mixed passes and sampling.
    Image nativeViews[128]{};
    Image* resource(VkImage h){
        if(auto i=image(h))return i;
        for(auto& m:imports)if(m.token&&m.targetUsage&&m.dedicated==h&&h){
            return &nativeViews[&m-imports];
        }
        return nullptr;
    }
    u8* pixels(Image* i,u32& pitch){
        if(i->imported){
            for(auto& m:imports)if(m.token&&m.token==i->memory){
                if(m.targetUsage&&!m.mapping){
                    if(m.nv12||m.format!=VK_FORMAT_R8G8B8A8_UNORM||m.stride<4ull*m.width||
                       u64(m.stride)*m.height>m.length)return nullptr;
                    void* p=mmap(nullptr,m.length,PROT_READ|PROT_WRITE,MAP_SHARED,m.fd,0);
                    if(p==MAP_FAILED)return nullptr;
                    m.mapping=p;
                }
                pitch=m.stride;
                return (u8*)m.mapping;
            }
            return nullptr;
        }
        auto m=find(memory,i->memory);
        pitch=i->w*i->bpp();
        return m?(u8*)m->data+i->offset:nullptr;
    }
    Slot memory[HeapSlots],modules[128];
    u64 serial=0;
    u32 used=0;
    ~Guest(){
        for(auto& m:memory)m.reset();
        for(auto& m:modules)m.reset();
    }
    template<unsigned N> Slot* find(Slot (&slots)[N],u64 id){
        for(auto& m:slots)if(id && id==m.token)return &m;
        return nullptr;
    }
    template<unsigned N> Slot* create(Slot (&slots)[N],u32 size){
        for(auto& m:slots)if(!m.token){
            m.data=calloc(1,size);
            if(!m.data)return nullptr;
            m.size=size; m.token=++serial;
            return &m;
        }
        return nullptr;
    }
};
Guest* guest(VkDevice d){return reinterpret_cast<Guest*>(d);}
static VkResult nativeExport(VkDevice d,const VkMemoryGetNativeBufferInfoOHOS* info,OH_NativeBuffer** out){
    if(!info||!out)return VK_ERROR_INVALID_EXTERNAL_HANDLE;
    for(auto& m:guest(d)->imports)if(m.token&&m.token==u64(info->memory)){
        if(m.api.retain(m.buffer))return VK_ERROR_INVALID_EXTERNAL_HANDLE;
        *out=m.buffer;return VK_SUCCESS;
    }
    return VK_ERROR_INVALID_EXTERNAL_HANDLE;
}
static VkResult importMemory(VkDevice d,const VkMemoryAllocateInfo* info,VkDeviceMemory* out){
    OH_NativeBuffer* b=nullptr;
    VkImage image{};
    for(auto p=(const VkBaseInStructure*)info->pNext;p;p=p->pNext){
        if(p->sType==VK_STRUCTURE_TYPE_IMPORT_NATIVE_BUFFER_INFO_OHOS)
            b=((const VkImportNativeBufferInfoOHOS*)p)->buffer;
        else if(p->sType==VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO){
            auto i=(const VkMemoryDedicatedAllocateInfo*)p;
            if(i->buffer)return VK_ERROR_FEATURE_NOT_PRESENT;
            image=i->image;
        }else return VK_ERROR_FEATURE_NOT_PRESENT;
    }
    if(!b)return VK_ERROR_FEATURE_NOT_PRESENT;
    auto g=guest(d);
    for(auto& m:g->imports)if(!m.token){
        if(!m.api.handle&&!m.api.open())return VK_ERROR_INVALID_EXTERNAL_HANDLE;
        auto h=m.api.handle(b);
        if(info->allocationSize!=allocationBytes(h)||m.api.retain(b))return VK_ERROR_INVALID_EXTERNAL_HANDLE;
        m.buffer=b;m.dedicated=image;m.width=h->width;m.height=h->height;m.stride=h->stride;m.nv12=h->format==24;m.format=nativeFormat(h->format);m.length=h->size;
        m.fd=fcntl(h->fd,F_DUPFD_CLOEXEC,0);
        if(m.fd<0){m.reset();return VK_ERROR_OUT_OF_HOST_MEMORY;}
        m.token=++g->serial;*out=VkDeviceMemory(m.token);return VK_SUCCESS;
    }
    return VK_ERROR_TOO_MANY_OBJECTS;
}
VkResult VKAPI_CALL allocate(VkDevice d,const VkMemoryAllocateInfo* info,const VkAllocationCallbacks* cb,VkDeviceMemory* out){
    if(!d||!info||!out||cb||info->sType!=VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO||
       info->memoryTypeIndex||!info->allocationSize)return VK_ERROR_FEATURE_NOT_PRESENT;
    auto g=guest(d);
    auto dedicated=(const VkMemoryDedicatedAllocateInfo*)info->pNext;
    if(dedicated&&(dedicated->sType!=VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO||dedicated->pNext))
        return importMemory(d,info,out);
    if(dedicated&&dedicated->image&&dedicated->buffer)return VK_ERROR_INITIALIZATION_FAILED;
    if(info->allocationSize>BlockBytes||info->allocationSize>HeapBytes-g->used)
        return VK_ERROR_OUT_OF_DEVICE_MEMORY;
    auto m=g->create(g->memory,u32(info->allocationSize));
    if(!m)return VK_ERROR_OUT_OF_HOST_MEMORY;
    if(dedicated){
        m->dedicatedImage=dedicated->image;
        m->dedicatedBuffer=dedicated->buffer;
    }
    g->used+=m->size;
    *out=VkDeviceMemory(m->token);
    return VK_SUCCESS;
}
void VKAPI_CALL drop(VkDevice d,VkDeviceMemory handle,const VkAllocationCallbacks*){
    auto g=guest(d);
    for(auto& m:g->imports)if(m.token&&m.token==u64(handle)){m.reset();return;}
    if(auto m=g->find(g->memory,u64(handle))){g->used-=m->size;m->reset();}
}
VkResult VKAPI_CALL map(VkDevice d,VkDeviceMemory handle,VkDeviceSize offset,VkDeviceSize size,VkMemoryMapFlags flags,void** out){
    auto g=guest(d);
    auto m=g->find(g->memory,u64(handle));
    if(!m||!out||flags||m->mapped||offset>=m->size||!size||
       (size!=VK_WHOLE_SIZE && size>m->size-offset))return VK_ERROR_MEMORY_MAP_FAILED;
    *out=(char*)m->data+offset;
    m->mapped=true;
    return VK_SUCCESS;
}
void VKAPI_CALL unmap(VkDevice d,VkDeviceMemory handle){
    auto g=guest(d);
    if(auto m=g->find(g->memory,u64(handle)))m->mapped=false;
}
VkResult VKAPI_CALL shader(VkDevice d,const VkShaderModuleCreateInfo* info,const VkAllocationCallbacks* cb,VkShaderModule* out){
    if(!d||!info||!out||cb||info->pNext||info->flags||info->sType!=VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO||
       !info->pCode||info->codeSize<20||info->codeSize%4||info->codeSize>MaxShaderWords*4||
       info->pCode[0]!=0x07230203){
#ifdef MALEVK_GUEST_LOG
        static u32 failures;
        if(info&&__atomic_fetch_add(&failures,1,__ATOMIC_RELAXED)<3){
            char detail[96];
            snprintf(detail,sizeof detail,"bytes%u_flags%u_chain%u",unsigned(info->codeSize),info->flags,unsigned(info->pNext!=nullptr));
            wsi::trace("unsupported shader",detail);
        }
#endif
        return VK_ERROR_FEATURE_NOT_PRESENT;
    }
    auto g=guest(d);
    auto m=g->create(g->modules,u32(info->codeSize));
    if(!m)return VK_ERROR_OUT_OF_HOST_MEMORY;
    memcpy(m->data,info->pCode,m->size);
    *out=VkShaderModule(m->token);
    return VK_SUCCESS;
}
void VKAPI_CALL destroyShader(VkDevice d,VkShaderModule handle,const VkAllocationCallbacks*){
    auto g=guest(d);
    if(auto m=g->find(g->modules,u64(handle)))m->reset();
}
VkResult transmit(Guest* g,const Upload& packet){
    if(!packet.valid(packet.bytes()))return VK_ERROR_FEATURE_NOT_PRESENT;
    ssize_t n;
    do n=send(g->session.s,&packet,packet.bytes(),MSG_NOSIGNAL);while(n<0&&errno==EINTR);
    if(n!=packet.bytes())return VK_ERROR_DEVICE_LOST;
    int32_t result;
    do n=recv(g->session.s,&result,sizeof result,MSG_TRUNC);while(n<0&&errno==EINTR);
    return n==sizeof result?VkResult(result):VK_ERROR_DEVICE_LOST;
}
}
#include "malevk-sets.h"
#include "malevk-surface.h"
#include "malevk-commands.h"
namespace {
#include "malevk-images.h"
#include "malevk-memory2.h"
VkResult VKAPI_CALL upload(VkDevice d,VkShaderModule vs,VkShaderModule fs,VkDeviceMemory memory,u32 offset,u32 width,u32 height){
    auto g=guest(d);
    auto v=g->find(g->modules,u64(vs)),f=g->find(g->modules,u64(fs)),m=g->find(g->memory,u64(memory));
    if(!v||!f||!m||!width||!height||width>MaxEdge||height>MaxEdge||offset>m->size||
       width*height*4>m->size-offset)return VK_ERROR_FEATURE_NOT_PRESENT;
    UploadStorage storage;
    if(!storage.data)return VK_ERROR_OUT_OF_HOST_MEMORY;
    auto& packet=*storage.data;
    packet.magic=TextureMagic;packet.width=width;packet.height=height;
    packet.vsBytes=v->size;packet.fsBytes=f->size;
    memcpy(packet.data,v->data,v->size);
    memcpy(packet.data+v->size/4,f->data,f->size);
    memcpy(packet.data+(v->size+f->size)/4,(char*)m->data+offset,width*height*4);
    return transmit(g,packet);
}
}
// Presentation transport is opened only after ordinary Vulkan device creation.
static VkResult VKAPI_CALL output(VkDevice d,int fd,int endpoint,u32 w,u32 h,malevk::Profile* profile){
    if(!d||fd<0||!profile||!w||!h||w>16384||h>16384)return VK_ERROR_INITIALIZATION_FAILED;
    auto g=guest(d);
    VkResult r=g->session.open(fd,endpoint);
    if(r)return r;
    g->context.socket=g->session.s;
    g->context.w=w;g->context.h=h;
    *profile=g->context.profile();
    return VK_SUCCESS;
}
static void VKAPI_CALL destroyDevice(VkDevice d,const VkAllocationCallbacks*){
    delete guest(d);
}
static void VKAPI_CALL getQueue(VkDevice d,u32 family,u32 index,VkQueue* out){
    *out=(family||index)?VK_NULL_HANDLE:VkQueue(&guest(d)->context.queue);
}
static void VKAPI_CALL getQueue2(VkDevice d,const VkDeviceQueueInfo2* info,VkQueue* out){
    if(!info||info->flags){*out=VK_NULL_HANDLE;return;}
    getQueue(d,info->queueFamilyIndex,info->queueIndex,out);
}
// Freeing or resetting a pool already releases unused command storage.
// Trimming must leave all allocated command buffers intact.
static void trimPool(VkDevice,VkCommandPool,VkCommandPoolTrimFlags){}
// The renderer enables the extension even on RGBA-only devices. Feature
// negotiation reports samplerYcbcrConversion=false, including on this path.
static VkResult createConversion(VkDevice,const VkSamplerYcbcrConversionCreateInfo*,
                                 const VkAllocationCallbacks*,VkSamplerYcbcrConversion* out){
    if(out)*out=VK_NULL_HANDLE;
    return VK_ERROR_FEATURE_NOT_PRESENT;
}
static void destroyConversion(VkDevice,VkSamplerYcbcrConversion,const VkAllocationCallbacks*){}
static VkResult VKAPI_CALL deviceIdle(VkDevice){return VK_SUCCESS;}
static VkResult VKAPI_CALL queueIdle(VkQueue){return VK_SUCCESS;}
// One record per failing device entry point and result class. Keep probes
// separate from real calls, and never record user data or object handles.
template<class T,T fn,int id> struct CheckedCall {
    static T get(const char*){return fn;}
};
template<class... A,VkResult (*fn)(A...),int id>
struct CheckedCall<VkResult (*)(A...),fn,id> {
    static inline const char* label=nullptr;
    static VkResult call(A... args){
        VkResult r=fn(args...);
        if(r<0){
            static u32 seen;
            u32 code=u32(-int(r));
            u32 bit=1u<<(code<31?code:31);
            if(!(__atomic_fetch_or(&seen,bit,__ATOMIC_RELAXED)&bit)){
                char detail[96];
                snprintf(detail,sizeof detail,"%s_error%u",__atomic_load_n(&label,__ATOMIC_ACQUIRE),code);
                wsi::trace("device failure",detail);
            }
        }
        return r;
    }
    static auto get(const char* n){
        __atomic_store_n(&label,n,__ATOMIC_RELEASE);
        return call;
    }
};
EXPORT VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vkGetDeviceProcAddr(VkDevice d,const char* name){
    if(!d||!name)return nullptr;
#define ENTRY(n,fn) if(!strcmp(name,#n)){PFN_##n typed=CheckedCall<PFN_##n,fn,__LINE__>::get(#n);return (PFN_vkVoidFunction)typed;}
    ENTRY(vkGetDeviceProcAddr,vkGetDeviceProcAddr)
    ENTRY(vkDestroyDevice,destroyDevice)
    ENTRY(vkGetDeviceQueue,getQueue)
    ENTRY(vkGetDeviceQueue2,getQueue2)
    ENTRY(vkDeviceWaitIdle,deviceIdle)
    ENTRY(vkQueueWaitIdle,queueIdle)
    ENTRY(vkGetNativeBufferPropertiesOHOS,nativeProperties)
    ENTRY(vkGetMemoryNativeBufferOHOS,nativeExport)
    ENTRY(vkGetImageMemoryRequirements2,imageRequirements2)
    ENTRY(vkGetImageMemoryRequirements2KHR,imageRequirements2)
    ENTRY(vkGetBufferMemoryRequirements2,bufferRequirements2)
    ENTRY(vkGetBufferMemoryRequirements2KHR,bufferRequirements2)
    ENTRY(vkGetImageSparseMemoryRequirements2,sparseRequirements2)
    ENTRY(vkGetImageSparseMemoryRequirements2KHR,sparseRequirements2)
    ENTRY(vkBindImageMemory2,bindImages2)
    ENTRY(vkBindImageMemory2KHR,bindImages2)
    ENTRY(vkBindBufferMemory2,bindBuffers2)
    ENTRY(vkBindBufferMemory2KHR,bindBuffers2)
    ENTRY(vkCreateImage,createImage)
    ENTRY(vkDestroyImage,destroyImage)
    ENTRY(vkGetImageMemoryRequirements,requirements)
    ENTRY(vkGetImageSubresourceLayout,subresource)
    ENTRY(vkBindImageMemory,bindImage)
    ENTRY(vkAllocateMemory,allocate)
    ENTRY(vkFreeMemory,drop)
    ENTRY(vkMapMemory,map)
    ENTRY(vkUnmapMemory,unmap)
    ENTRY(vkCreateShaderModule,shader)
    ENTRY(vkDestroyShaderModule,destroyShader)
    ENTRY(vkTrimCommandPool,trimPool)
    ENTRY(vkTrimCommandPoolKHR,trimPool)
    ENTRY(vkCreateSamplerYcbcrConversion,createConversion)
    ENTRY(vkCreateSamplerYcbcrConversionKHR,createConversion)
    ENTRY(vkDestroySamplerYcbcrConversion,destroyConversion)
    ENTRY(vkDestroySamplerYcbcrConversionKHR,destroyConversion)
    ENTRY(vkGetDescriptorSetLayoutSupport,wsi::layoutSupport)
    ENTRY(vkGetDescriptorSetLayoutSupportKHR,wsi::layoutSupport)
    ENTRY(vkCreateDescriptorSetLayout,wsi::setLayout)
    ENTRY(vkDestroyDescriptorSetLayout,wsi::dropSetLayout)
    ENTRY(vkCreateDescriptorPool,wsi::descriptorPool)
    ENTRY(vkDestroyDescriptorPool,wsi::dropDescriptorPool)
    ENTRY(vkAllocateDescriptorSets,wsi::allocateSets)
    ENTRY(vkFreeDescriptorSets,wsi::freeSets)
    ENTRY(vkResetDescriptorPool,wsi::resetSets)
    ENTRY(vkUpdateDescriptorSets,wsi::updateSets)
    ENTRY(vkCmdBindDescriptorSets,wsi::bindSets)
    ENTRY(vkCreateSampler,wsi::sampler)
    ENTRY(vkDestroySampler,wsi::dropSampler)
    ENTRY(vkCreatePipelineCache,wsi::cacheCreate)
    ENTRY(vkDestroyPipelineCache,wsi::cacheDestroy)
    ENTRY(vkGetPipelineCacheData,wsi::cacheData)
    ENTRY(vkMergePipelineCaches,wsi::cacheMerge)
    ENTRY(vkFlushMappedMemoryRanges,wsi::mappedRanges)
    ENTRY(vkInvalidateMappedMemoryRanges,wsi::mappedRanges)
    ENTRY(vkCmdPipelineBarrier,wsi::barrier)
    ENTRY(vkCreateBuffer,wsi::createBuffer)
    ENTRY(vkGetBufferMemoryRequirements,wsi::bufferRequirements)
    ENTRY(vkBindBufferMemory,wsi::bindMemory)
    ENTRY(vkDestroyBuffer,wsi::destroyBuffer)
    ENTRY(vkCreatePipelineLayout,wsi::layout)
    ENTRY(vkDestroyPipelineLayout,wsi::destroyLayout)
    ENTRY(vkCreateGraphicsPipelines,wsi::pipelines)
    ENTRY(vkDestroyPipeline,wsi::destroyPipeline)
    ENTRY(vkCmdBindVertexBuffers,wsi::bindVertices)
    ENTRY(vkCmdBindIndexBuffer,wsi::bindIndices)
    ENTRY(vkCmdDrawIndexed,wsi::indexed)
    ENTRY(vkBeginCommandBuffer,wsi::begin)

    ENTRY(vkCmdBindPipeline,wsi::bindPipeline)
    ENTRY(vkCmdSetViewport,wsi::viewport)
    ENTRY(vkCmdSetScissor,wsi::scissor)
    ENTRY(vkCmdPushConstants,wsi::constants)
    ENTRY(vkCmdDraw,wsi::draw)
    ENTRY(vkCmdEndRenderPass,Context::endPass)
    ENTRY(vkEndCommandBuffer,wsi::endCommand)
    ENTRY(vkCmdFillBuffer,wsi::fill)
    ENTRY(vkCmdCopyBuffer,wsi::copyBuffer)
    ENTRY(vkCmdCopyImage,wsi::copyImage)
    ENTRY(vkCmdBlitImage,wsi::blitImage)
    ENTRY(vkCmdUpdateBuffer,wsi::updateBuffer)
    ENTRY(vkCmdClearAttachments,wsi::clearAttachments)
    ENTRY(vkCmdClearColorImage,wsi::clearImage)
    ENTRY(vkCmdCopyImageToBuffer,wsi::readImage)
    ENTRY(vkCmdCopyBufferToImage,wsi::writeImage)
    ENTRY(vkCreateSwapchainKHR,wsi::create)
    ENTRY(vkDestroySwapchainKHR,wsi::destroy)
    ENTRY(vkGetSwapchainImagesKHR,wsi::images)
    ENTRY(vkAcquireNextImageKHR,wsi::acquire)
    ENTRY(vkQueuePresentKHR,wsi::present)
    ENTRY(vkCreateFence,wsi::fence)
    ENTRY(vkDestroyFence,wsi::destroyFence)
    ENTRY(vkGetFenceStatus,wsi::status)
    ENTRY(vkWaitForFences,wsi::wait)
    ENTRY(vkResetFences,wsi::reset)
    ENTRY(vkGetSemaphoreCounterValue,wsi::counterValue)
    ENTRY(vkGetSemaphoreCounterValueKHR,wsi::counterValue)
    ENTRY(vkSignalSemaphore,wsi::signalValue)
    ENTRY(vkSignalSemaphoreKHR,wsi::signalValue)
    ENTRY(vkWaitSemaphores,wsi::waitValues)
    ENTRY(vkWaitSemaphoresKHR,wsi::waitValues)
    ENTRY(vkImportSemaphoreFdKHR,wsi::importSemaphore)
    ENTRY(vkGetSemaphoreFdKHR,wsi::exportSemaphore)
    ENTRY(vkCreateSemaphore,wsi::semaphore)
    ENTRY(vkDestroySemaphore,wsi::destroySemaphore)
    ENTRY(vkCreateCommandPool,wsi::pool)
    ENTRY(vkDestroyCommandPool,wsi::destroyPool)
    ENTRY(vkResetCommandPool,wsi::resetPool)
    ENTRY(vkAllocateCommandBuffers,wsi::commands)
    ENTRY(vkFreeCommandBuffers,wsi::freeCommands)
    ENTRY(vkResetCommandBuffer,wsi::resetCommand)
    ENTRY(vkCreateRenderPass,wsi::pass)
    ENTRY(vkDestroyRenderPass,wsi::destroyPass)
    ENTRY(vkGetRenderAreaGranularity,wsi::granularity)
    ENTRY(vkCreateFramebuffer,wsi::framebuffer)
    ENTRY(vkDestroyFramebuffer,wsi::destroyFramebuffer)
    ENTRY(vkCreateImageView,wsi::view)
    ENTRY(vkDestroyImageView,wsi::destroyView)
    ENTRY(vkCmdBeginRenderPass,wsi::beginPass)
    ENTRY(vkQueueSubmit,wsi::submit)
    if(!strcmp(name,"vkGetSwapchainGrallocUsageOHOS"))return (PFN_vkVoidFunction)wsi::usage;
    if(!strcmp(name,"vkAcquireImageOHOS"))return (PFN_vkVoidFunction)wsi::acquireNative;
    if(!strcmp(name,"vkQueueSignalReleaseImageOHOS"))return (PFN_vkVoidFunction)wsi::releaseNative;
#undef ENTRY
    if(!strcmp(name,"malevkOutput"))return (PFN_vkVoidFunction)output;
    if(!strcmp(name,"malevkUploadImages"))return (PFN_vkVoidFunction)uploadImages;
    if(!strcmp(name,"malevkUploadTexture"))return (PFN_vkVoidFunction)upload;
    // Querying an unsupported function can be a normal loader probe.
    // Log only a few relevant names without treating them as failures.
    if(!strncmp(name,"vkCreate",8)||!strncmp(name,"vkBind",6)||strstr(name,"OHOS")){
        static u32 probes;
        if(__atomic_fetch_add(&probes,1,__ATOMIC_RELAXED)<16)wsi::trace("unavailable lookup",name);
    }
    return nullptr;
}
#include "malevk-icd.h"
