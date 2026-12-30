// Synchronous, single-queue WSI. The Android renderer waits for completion
// before acknowledging a batch, so a successful flush needs no GPU fence fd.
namespace wsi {
// DDGR combines color, transfer, sampling and input-attachment usage (151).
// Image storage limits are separate from the inline texture upload limit.
constexpr u32 rgbaUsage=VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT|
    VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT;
static bool colorUsage(u32 usage){
    return (usage&VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT)&&!(usage&~rgbaUsage);
}
static u32 storageEdge(VkImageTiling tiling,u32 usage){
    if(tiling==VK_IMAGE_TILING_OPTIMAL&&colorUsage(usage))return 4096;
    return (usage&VK_IMAGE_USAGE_SAMPLED_BIT)?malevk::MaxEdge:1024;
}
struct NativeInfo {VkStructureType type;const void* next;BufferHandle* handle;};
static VkResult usage(VkDevice,VkFormat f,VkImageUsageFlags,u64* out){
    if(f!=VK_FORMAT_R8G8B8A8_UNORM)return VK_ERROR_FORMAT_NOT_SUPPORTED;
    *out=0x308;return VK_SUCCESS;
}
static VkResult nativeImage(const VkImageCreateInfo* ci,VkImage* out){
    bool external=false;
    for(auto p=(const VkBaseInStructure*)ci->pNext;p;p=p->pNext){
        if(p->sType==VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO)
            external=((const VkExternalMemoryImageCreateInfo*)p)->handleTypes==VK_EXTERNAL_MEMORY_HANDLE_TYPE_OH_NATIVE_BUFFER_BIT_OHOS;
        if(p->sType==VK_STRUCTURE_TYPE_EXTERNAL_FORMAT_OHOS&&((const VkExternalFormatOHOS*)p)->externalFormat)
            return VK_ERROR_FORMAT_NOT_SUPPORTED;
        if(int(p->sType)!=1000453001)continue;
        auto h=((const NativeInfo*)p)->handle;
        if(!h||h->fd<0||h->format!=12||h->width<=0||h->height<=0||
           h->width>16384||h->height>16384||ci->extent.width!=u32(h->width)||
           ci->extent.height!=u32(h->height)||ci->extent.depth!=1||
           ci->format!=VK_FORMAT_R8G8B8A8_UNORM||ci->imageType!=VK_IMAGE_TYPE_2D||
           ci->arrayLayers!=1||ci->mipLevels!=1||ci->samples!=VK_SAMPLE_COUNT_1_BIT||
           !colorUsage(ci->usage))return VK_ERROR_FORMAT_NOT_SUPPORTED;
        auto t=new Target{};
        if(!t)return VK_ERROR_OUT_OF_HOST_MEMORY;
        t->fd=fcntl(h->fd,F_DUPFD_CLOEXEC,0);
        if(t->fd<0){delete t;return VK_ERROR_INVALID_EXTERNAL_HANDLE;}
        t->w=h->width;t->h=h->height;
        *out=VkImage(t);return VK_SUCCESS;
    }
    if(!external||ci->flags||ci->imageType!=VK_IMAGE_TYPE_2D||ci->extent.depth!=1||
       !ci->extent.width||ci->extent.width>16384||!ci->extent.height||ci->extent.height>16384||
       ci->format!=VK_FORMAT_R8G8B8A8_UNORM||ci->arrayLayers!=1||ci->mipLevels!=1||
       ci->tiling!=VK_IMAGE_TILING_OPTIMAL||ci->samples!=VK_SAMPLE_COUNT_1_BIT||
       !colorUsage(ci->usage))return VK_ERROR_FORMAT_NOT_SUPPORTED;
    auto t=new Target{};
    if(!t)return VK_ERROR_OUT_OF_HOST_MEMORY;
    t->w=ci->extent.width;t->h=ci->extent.height;t->external=true;
    *out=VkImage(t);return VK_SUCCESS;
}
static VkResult acquireNative(VkDevice d,VkImage image,int fd,VkSemaphore sem,VkFence f){
    auto r=waitFd(fd);
    if(r)return r;
    auto t=(Target*)image;
    if(!t||guest(d)->image(image)||t->acquired)return VK_ERROR_OUT_OF_DATE_KHR;
    t->acquired=true;signal(sem,f);return VK_SUCCESS;
}
static VkResult releaseNative(VkQueue q,u32 n,const VkSemaphore* sem,VkImage image,int* fd){
    auto t=(Target*)image;
    if(!t||((Guest*)((Context::Queue*)q)->owner)->image(image)||!t->acquired||!consume(n,sem))return VK_ERROR_OUT_OF_DATE_KHR;
    t->acquired=false;if(fd)*fd=-1;return VK_SUCCESS;
}
struct Transfer {
    u8 *dst,*src;
    u32 bytes,rows,dstStride,srcStride,pattern;
    void run()const{
        if(!src){
            for(u32 j=0;j<bytes;j+=4)memcpy(dst+j,&pattern,4);
        }else for(u32 j=0;j<rows;j++)memmove(dst+j*dstStride,src+j*srcStride,bytes);
    }
};
struct Command {
    Context ctx;
    VkDevice device{};
    Transfer transfers[64]{};
    u32 transferCount=0;
    DrawState state{},draws[MaxPrograms]{};
    u32 count=0;
    Target* target=nullptr;
    Command* next=nullptr;
};
#include "malevk-transfer.h"
#include "malevk-pipeline.h"
#include "malevk-compat.h"
struct Pool { Command* first=nullptr; };
static VkResult pool(VkDevice,const VkCommandPoolCreateInfo* ci,const VkAllocationCallbacks* cb,VkCommandPool* out){
    if(cb||ci->pNext||ci->queueFamilyIndex||ci->flags&~3u)return VK_ERROR_FEATURE_NOT_PRESENT;
    *out=VkCommandPool(new Pool{});
    return *out?VK_SUCCESS:VK_ERROR_OUT_OF_HOST_MEMORY;
}
static void destroyPool(VkDevice,VkCommandPool handle,const VkAllocationCallbacks*){
    auto p=(Pool*)handle;
    if(!p)return;
    while(p->first){auto c=p->first;p->first=c->next;delete c;}
    delete p;
}
static void freeCommands(VkDevice,VkCommandPool handle,u32 n,const VkCommandBuffer* buffers){
    auto p=(Pool*)handle;
    for(u32 i=0;i<n;i++){
        auto link=&p->first;
        while(*link&&*link!=(Command*)buffers[i])link=&(*link)->next;
        if(*link){auto c=*link;*link=c->next;delete c;}
    }
}
static VkResult commands(VkDevice d,const VkCommandBufferAllocateInfo* ci,VkCommandBuffer* out){
    if(ci->pNext||ci->level!=VK_COMMAND_BUFFER_LEVEL_PRIMARY)return VK_ERROR_FEATURE_NOT_PRESENT;
    auto p=(Pool*)ci->commandPool;
    for(u32 i=0;i<ci->commandBufferCount;i++){
        auto c=new Command{};
        if(!c){
            freeCommands(d,ci->commandPool,i,out);
            memset(out,0,ci->commandBufferCount*sizeof(*out));
            return VK_ERROR_OUT_OF_HOST_MEMORY;
        }
        c->device=d;set_loader_magic_value(c);
        c->next=p->first;p->first=c;out[i]=VkCommandBuffer(c);
    }
    return VK_SUCCESS;
}
static VkResult resetCommand(VkCommandBuffer handle,VkCommandBufferResetFlags){
    auto c=(Command*)handle;
    c->target=nullptr;c->ctx.state=Context::Idle;return VK_SUCCESS;
}
static VkResult resetPool(VkDevice,VkCommandPool handle,VkCommandPoolResetFlags){
    for(auto c=((Pool*)handle)->first;c;c=c->next)resetCommand(VkCommandBuffer(c),0);
    return VK_SUCCESS;
}
static VkResult view(VkDevice d,const VkImageViewCreateInfo* ci,const VkAllocationCallbacks* cb,VkImageView* out){
    auto r=ci->subresourceRange;
    if(cb||ci->flags||ci->pNext||ci->viewType!=VK_IMAGE_VIEW_TYPE_2D||
       ci->format!=VK_FORMAT_R8G8B8A8_UNORM||!ci->image||
       r.aspectMask!=VK_IMAGE_ASPECT_COLOR_BIT||r.baseMipLevel||r.baseArrayLayer||
       r.levelCount!=1||r.layerCount!=1)return VK_ERROR_FEATURE_NOT_PRESENT;
    *out=VkImageView(ci->image);return VK_SUCCESS;
}
static void destroyView(VkDevice,VkImageView,const VkAllocationCallbacks*){}
static VkResult pass(VkDevice,const VkRenderPassCreateInfo* ci,const VkAllocationCallbacks* cb,VkRenderPass* out){
    if(cb||ci->flags||ci->pNext||ci->attachmentCount!=1||ci->subpassCount!=1)return VK_ERROR_FEATURE_NOT_PRESENT;
    if(!ci->pAttachments||!ci->pSubpasses)return VK_ERROR_FEATURE_NOT_PRESENT;
    auto& a=*ci->pAttachments;auto& s=*ci->pSubpasses;
    if(a.format!=VK_FORMAT_R8G8B8A8_UNORM||a.samples!=VK_SAMPLE_COUNT_1_BIT||
       a.loadOp!=VK_ATTACHMENT_LOAD_OP_CLEAR||a.storeOp!=VK_ATTACHMENT_STORE_OP_STORE||
       s.pipelineBindPoint!=VK_PIPELINE_BIND_POINT_GRAPHICS||s.colorAttachmentCount!=1||
       !s.pColorAttachments||s.pColorAttachments->attachment||s.inputAttachmentCount||s.pDepthStencilAttachment||
       s.pResolveAttachments||s.preserveAttachmentCount)return VK_ERROR_FEATURE_NOT_PRESENT;
    *out=VkRenderPass(new u32(1));return *out?VK_SUCCESS:VK_ERROR_OUT_OF_HOST_MEMORY;
}
static void destroyPass(VkDevice,VkRenderPass p,const VkAllocationCallbacks*){delete (u32*)p;}
static void granularity(VkDevice,VkRenderPass,VkExtent2D* out){*out={1,1};}
static VkResult framebuffer(VkDevice d,const VkFramebufferCreateInfo* ci,const VkAllocationCallbacks* cb,VkFramebuffer* out){
    if(cb||ci->pNext||ci->flags||ci->attachmentCount!=1||ci->layers!=1)return VK_ERROR_FEATURE_NOT_PRESENT;
    if(!ci->pAttachments||!ci->pAttachments[0]||guest(d)->image(VkImage(ci->pAttachments[0])))return VK_ERROR_FEATURE_NOT_PRESENT;
    auto t=(Target*)ci->pAttachments[0];
    if(t->w!=ci->width||t->h!=ci->height)return VK_ERROR_FEATURE_NOT_PRESENT;
    *out=VkFramebuffer(t);return VK_SUCCESS;
}
static void destroyFramebuffer(VkDevice,VkFramebuffer,const VkAllocationCallbacks*){}
static void beginPass(VkCommandBuffer handle,const VkRenderPassBeginInfo* info,VkSubpassContents mode){
    if(Context::from(handle).socket>=0)return Context::beginPass(handle,info,mode);
    auto c=(Command*)handle;
    auto& x=c->ctx;
    if(!info||!info->framebuffer||!info->renderPass){x.recorder.bad=true;trace("error: invalid render target");return;}
    c->target=(Target*)info->framebuffer;
    x.w=c->target->w;x.h=c->target->h;
    auto ci=*info;ci.framebuffer=VkFramebuffer(&x);ci.renderPass=VkRenderPass(&x);
    Context::beginPass(handle,&ci,mode);
}
static VkResult submit(VkQueue queue,u32 n,const VkSubmitInfo* batches,VkFence fence){
    if(((Context::Queue*)queue)->owner->socket>=0)return Context::submit(queue,n,batches,fence);
    for(u32 j=0;j<n;j++){
        auto& b=batches[j];
        const VkTimelineSemaphoreSubmitInfo* values=nullptr;
        auto readyResult=beginBatch(b,values);
        if(readyResult!=VK_SUCCESS)return readyResult;
        for(u32 i=0;i<b.commandBufferCount;i++){
            auto c=(Command*)b.pCommandBuffers[i];
            if(!c||c->ctx.state!=Context::Executable)return VK_ERROR_FEATURE_NOT_PRESENT;
            for(u32 k=0;k<c->transferCount;k++)c->transfers[k].run();
            if(!c->target)continue;
            auto r=c->target->render(c->ctx.recorder,c->draws,c->count);
            if(r)return r;
        }
        // Publish completion only after all command execution and host replies.
        for(u32 i=0;i<b.signalSemaphoreCount;i++){
            auto s=(SemaphoreState*)b.pSignalSemaphores[i];
            if(s->timeline){
                if(!s->advance(values->pSignalSemaphoreValues[i]))return VK_ERROR_INITIALIZATION_FAILED;
            }else s->permanent.set(true);
        }
    }
    signal(VK_NULL_HANDLE,fence);return VK_SUCCESS;
}
}
