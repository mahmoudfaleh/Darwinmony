// Synchronous, single-queue WSI. The Android renderer waits for completion
// before acknowledging a batch, so a successful flush needs no GPU fence fd.
namespace wsi {
// DDGR combines color, transfer, sampling and input-attachment usage (151).
// Image storage limits are separate from the inline texture upload limit.
constexpr u32 rgbaUsage=VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT|
    VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT|
    VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT;
static bool validUsage(u32 usage){
    if(!usage||(usage&~rgbaUsage))return false;
    if(!(usage&VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT))return true;
    return (usage&VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT)&&
        !(usage&~(VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT|VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT));
}
static bool colorUsage(u32 usage){
    return (usage&VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT)&&validUsage(usage);
}
static bool sampleUsage(u32 usage){
    return (usage&VK_IMAGE_USAGE_SAMPLED_BIT)&&!(usage&~(VK_IMAGE_USAGE_SAMPLED_BIT|
        VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT));
}
static bool storageFormat(VkFormat f){
    return f==VK_FORMAT_R8G8B8A8_UNORM||f==VK_FORMAT_B8G8R8A8_UNORM||f==VK_FORMAT_R8_UNORM;
}
static u32 storageEdge(VkImageTiling tiling,u32 usage){
    if(tiling==VK_IMAGE_TILING_OPTIMAL&&(colorUsage(usage)||sampleUsage(usage)))return 4096;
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
    t->w=ci->extent.width;t->h=ci->extent.height;t->external=true;t->usage=ci->usage;
    *out=VkImage(t);return VK_SUCCESS;
}
static VkResult acquireNative(VkDevice d,VkImage image,int fd,VkSemaphore sem,VkFence f){
    auto r=waitFd(fd);
    if(r)return r;
    auto t=(Target*)image;
    if(!t||guest(d)->image(image)||(t->external?t->fd<0:t->acquired))return VK_ERROR_OUT_OF_DATE_KHR;
    t->acquired=true;signal(sem,f);return VK_SUCCESS;
}
static VkResult releaseNative(VkQueue q,u32 n,const VkSemaphore* sem,VkImage image,int* fd){
    auto t=(Target*)image;
    if(!t||((Guest*)((Context::Queue*)q)->owner)->image(image)||(!t->acquired&&!(t->external&&t->fd>=0))||!consume(n,sem))return VK_ERROR_OUT_OF_DATE_KHR;
    // External buffers stay bound across OHOS frames. Only a window image
    // requires an explicit acquire before the next synchronous submission.
    t->acquired=false;
    if(fd)*fd=-1;return VK_SUCCESS;
}
#include "malevk-blit.h"
struct Transfer {
    u8 *dst,*src;
    u32 bytes,rows,dstStride,srcStride,pattern;
    bool owned=false;
    Blit blit{};
    void run(Guest* g)const{
        auto sync=[&](bool end){
            for(auto& m:g->imports)if(m.mapping){
                if(u64(dst)-u64(m.mapping)<m.length||u64(src)-u64(m.mapping)<m.length)
                    cpu_sync(m.fd,end);
            }
        };
        sync(false);
        copy();
        sync(true);
    }
    void copy()const{
        if(blit.sb){blit.run(src,dst,srcStride,dstStride);return;}
        if(!src){
            for(u32 y=0;y<rows;y++)for(u32 j=0;j<bytes;j+=4)
                memcpy(dst+y*dstStride+j,&pattern,bytes-j<4?bytes-j:4);
        }else for(u32 j=0;j<rows;j++)memmove(dst+j*dstStride,src+j*srcStride,bytes);
    }
};
struct Command {
    Context ctx;
    VkDevice device{};
    Transfer transfers[512]{};
    u32 transferCount=0;
    DrawState state{},draws[MaxPrograms]{};
    u32 count=0;
    Target* target=nullptr;
    Command* next=nullptr;
    // One renderer transaction per pass. Keep descriptor references live until submit.
    struct Pass {
        Recorder recorder;
        DrawState draws[MaxPrograms];
        u32 count,transferEnd;
        Target* target;
        Pass* next;
    };
    Pass *first=nullptr,*last=nullptr;
    u32 saved=0;
    void discard(){
        for(u32 i=0;i<transferCount;i++)if(transfers[i].owned)free(transfers[i].src);
        transferCount=0;
        while(first){auto p=first;first=p->next;delete p;}
        last=nullptr;saved=0;
    }
    ~Command(){discard();}
    // Continue large passes in another synchronous transaction. Preserve
    // the render area, bindings and constants, and LOAD both prior outputs.
    bool resumePass(){
        auto current=target;
        auto begin=ctx.recorder.b.ops[0];
        if(!current||!savePass())return false;
        target=current;
        begin.data[4]=1;
        if(begin.data[9])begin.data[9]=(begin.data[9]&31u)|96u;
        ctx.recorder.b.ops[0]=begin;
        ctx.recorder.b.count=1;
        ctx.state=Context::Inside;
        return true;
    }
    bool savePass(){
        if(saved>=255||ctx.recorder.end()!=VK_SUCCESS)return false;
        auto p=new Pass{};
        if(!p)return false;
        p->recorder=ctx.recorder;p->count=count;p->target=target;
        for(u32 i=0;i<count;i++)p->draws[i]=draws[i];
        if(last)last->next=p;else first=p;
        p->transferEnd=transferCount;last=p;++saved;count=0;target=nullptr;
        ctx.state=Context::Recording;
        return true;
    }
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
    c->discard();c->target=nullptr;c->ctx.state=Context::Idle;return VK_SUCCESS;
}
static VkResult resetPool(VkDevice,VkCommandPool handle,VkCommandPoolResetFlags){
    for(auto c=((Pool*)handle)->first;c;c=c->next)resetCommand(VkCommandBuffer(c),0);
    return VK_SUCCESS;
}
static VkResult view(VkDevice d,const VkImageViewCreateInfo* ci,const VkAllocationCallbacks* cb,VkImageView* out){
    auto r=ci->subresourceRange;
    if(cb||ci->flags||ci->pNext||ci->viewType!=VK_IMAGE_VIEW_TYPE_2D||
       !storageFormat(ci->format)||!ci->image||
       r.aspectMask!=VK_IMAGE_ASPECT_COLOR_BIT||r.baseMipLevel||r.baseArrayLayer||
       (r.levelCount!=1&&r.levelCount!=VK_REMAINING_MIP_LEVELS)||(r.layerCount!=1&&r.layerCount!=VK_REMAINING_ARRAY_LAYERS))return VK_ERROR_FEATURE_NOT_PRESENT;
    auto local=guest(d)->image(ci->image);
    if(ci->format!=(local?local->format:VK_FORMAT_R8G8B8A8_UNORM))return VK_ERROR_FORMAT_NOT_SUPPORTED;
    *out=VkImageView(ci->image);return VK_SUCCESS;
}
static void destroyView(VkDevice,VkImageView,const VkAllocationCallbacks*){}
struct PairedPass {
    Route route;
    VkFormat formats[2];
};
static PairedPass* paired(VkRenderPass p){return u64(p)>3?(PairedPass*)p:nullptr;}
static VkResult pass(VkDevice,const VkRenderPassCreateInfo* ci,const VkAllocationCallbacks* cb,VkRenderPass* out){
#ifdef MALEVK_GUEST_LOG
    static u32 probes;
    if(__atomic_fetch_add(&probes,1,__ATOMIC_RELAXED)<4&&ci->attachmentCount&&ci->pAttachments&&ci->subpassCount&&ci->pSubpasses){
        char detail[96];
        auto& a=ci->pAttachments[0];auto& sub=ci->pSubpasses[0];
        snprintf(detail,sizeof detail,"attachments%u_fmt%u_samples%u_load%u_store%u_inputs%u_depth%u_subpasses%u",
            ci->attachmentCount,unsigned(a.format),unsigned(a.samples),unsigned(a.loadOp),unsigned(a.storeOp),
            sub.inputAttachmentCount,unsigned(sub.pDepthStencilAttachment!=nullptr),ci->subpassCount);
        trace("render pass",detail);
    }
#endif
    if(cb||ci->flags||ci->pNext||!ci->attachmentCount||ci->attachmentCount>2||ci->subpassCount!=1||
       !ci->pAttachments||!ci->pSubpasses)return VK_ERROR_FEATURE_NOT_PRESENT;
    if(ci->attachmentCount==2){
        auto& sub=ci->pSubpasses[0];
        if(sub.pipelineBindPoint||!sub.colorAttachmentCount||sub.colorAttachmentCount>2||!sub.pColorAttachments||
           sub.inputAttachmentCount>1||(sub.inputAttachmentCount&&!sub.pInputAttachments)||sub.preserveAttachmentCount||
           (sub.pDepthStencilAttachment&&sub.pDepthStencilAttachment->attachment!=VK_ATTACHMENT_UNUSED))
            return VK_ERROR_FEATURE_NOT_PRESENT;
        u32 first=sub.pColorAttachments[0].attachment;
        if(first>1||(sub.colorAttachmentCount==2&&sub.pColorAttachments[1].attachment!=1-first))
            return VK_ERROR_FEATURE_NOT_PRESENT;
        for(u32 i=0;i<sub.colorAttachmentCount;i++)
            if(sub.pResolveAttachments&&sub.pResolveAttachments[i].attachment!=VK_ATTACHMENT_UNUSED)
                return VK_ERROR_FEATURE_NOT_PRESENT;
        u32 input=sub.inputAttachmentCount?sub.pInputAttachments[0].attachment:VK_ATTACHMENT_UNUSED;
        if(input!=VK_ATTACHMENT_UNUSED&&input>1)return VK_ERROR_FEATURE_NOT_PRESENT;
        PairedPass result{};
        result.route.bits=sub.colorAttachmentCount|(first<<2)|((input+1)<<3);
        for(u32 i=0;i<2;i++){
            auto& a=ci->pAttachments[i];
            if(!storageFormat(a.format)||a.samples!=VK_SAMPLE_COUNT_1_BIT||a.flags||
               u32(a.loadOp)>VK_ATTACHMENT_LOAD_OP_DONT_CARE||u32(a.storeOp)>VK_ATTACHMENT_STORE_OP_DONT_CARE)
                return VK_ERROR_FEATURE_NOT_PRESENT;
            result.formats[i]=a.format;
            if(a.loadOp==VK_ATTACHMENT_LOAD_OP_LOAD)result.route.bits|=32u<<i;
            if(a.loadOp==VK_ATTACHMENT_LOAD_OP_CLEAR)result.route.bits|=128u<<i;
        }
        if(!result.route.valid())return VK_ERROR_FEATURE_NOT_PRESENT;
        *out=VkRenderPass(new PairedPass(result));
        return *out?VK_SUCCESS:VK_ERROR_OUT_OF_HOST_MEMORY;
    }
    auto& a=*ci->pAttachments;auto& s=*ci->pSubpasses;
    if(!storageFormat(a.format)||a.samples!=VK_SAMPLE_COUNT_1_BIT||
       (a.loadOp!=VK_ATTACHMENT_LOAD_OP_CLEAR&&a.loadOp!=VK_ATTACHMENT_LOAD_OP_LOAD&&a.loadOp!=VK_ATTACHMENT_LOAD_OP_DONT_CARE)||
       (a.storeOp!=VK_ATTACHMENT_STORE_OP_STORE&&a.storeOp!=VK_ATTACHMENT_STORE_OP_DONT_CARE)||
       s.pipelineBindPoint!=VK_PIPELINE_BIND_POINT_GRAPHICS||s.colorAttachmentCount!=1||
       !s.pColorAttachments||s.pColorAttachments->attachment||
       s.inputAttachmentCount>1||(s.inputAttachmentCount&&(!s.pInputAttachments||
       (s.pInputAttachments[0].attachment!=0&&s.pInputAttachments[0].attachment!=VK_ATTACHMENT_UNUSED)))||
       (s.pDepthStencilAttachment&&s.pDepthStencilAttachment->attachment!=VK_ATTACHMENT_UNUSED)||
       (s.pResolveAttachments&&s.pResolveAttachments[0].attachment!=VK_ATTACHMENT_UNUSED)||s.preserveAttachmentCount)return VK_ERROR_FEATURE_NOT_PRESENT;
    // All supported passes have the same compatibility class.
    *out=a.loadOp==VK_ATTACHMENT_LOAD_OP_LOAD?VkRenderPass(2):a.loadOp==VK_ATTACHMENT_LOAD_OP_CLEAR?VkRenderPass(1):VkRenderPass(3);
    return VK_SUCCESS;
}
static void destroyPass(VkDevice,VkRenderPass p,const VkAllocationCallbacks*){delete paired(p);}
static void granularity(VkDevice,VkRenderPass,VkExtent2D* out){*out={1,1};}
static VkResult framebuffer(VkDevice d,const VkFramebufferCreateInfo* ci,const VkAllocationCallbacks* cb,VkFramebuffer* out){
    auto pair=paired(ci->renderPass);
    if(cb||ci->pNext||ci->flags||!ci->width||!ci->height||ci->attachmentCount!=(pair?2u:1u)||ci->layers!=1)return rejected(14,"framebuffer_configuration");
    if(!ci->pAttachments||!ci->pAttachments[0])return rejected(15,"framebuffer_view");
    auto handle=VkImage(ci->pAttachments[0]);
    if(pair){
        if(ci->pAttachments[0]==ci->pAttachments[1])return rejected(16,"framebuffer_alias");
        for(u32 i=0;i<2;i++){
            auto im=guest(d)->resource(VkImage(ci->pAttachments[i]));
            if(!im||im->nv12||im->format!=pair->formats[i]||im->w<ci->width||im->h<ci->height||
               ((pair->route.colors()==2||pair->route.first()==i)&&!colorUsage(im->usage))||
               (pair->route.input()==i+1&&!(im->usage&VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT)))
                return rejected(17,"framebuffer_pair");
        }
    }
    auto im=guest(d)->resource(handle);
    if(im&&(pair||!im->imported||im->w!=ci->width||im->h!=ci->height)){
        if(im->nv12||(!pair&&!colorUsage(im->usage))||im->w<ci->width||im->h<ci->height)
            return rejected(18,"framebuffer_usage");
        auto t=new Target{};
        if(!t)return VK_ERROR_OUT_OF_HOST_MEMORY;
        t->w=ci->width;t->h=ci->height;t->acquired=true;t->owner=d;t->local=handle;
        if(pair){t->second=VkImage(ci->pAttachments[1]);t->route=pair->route;}
        *out=VkFramebuffer(t);return VK_SUCCESS;
    }
    if(im&&!colorUsage(im->usage))return rejected(19,"framebuffer_native_usage");
    auto t=(Target*)ci->pAttachments[0];
    if(t->w!=ci->width||t->h!=ci->height)return rejected(20,"framebuffer_extent");
    *out=VkFramebuffer(t);return VK_SUCCESS;
}
static void destroyFramebuffer(VkDevice,VkFramebuffer fb,const VkAllocationCallbacks*){
    auto t=(Target*)fb;
    if(t&&t->local)delete t;
}
static void beginPass(VkCommandBuffer handle,const VkRenderPassBeginInfo* info,VkSubpassContents mode){
    if(Context::from(handle).socket>=0)return Context::beginPass(handle,info,mode);
    auto c=(Command*)handle;
    auto& x=c->ctx;
    if(!info||!info->framebuffer||!info->renderPass){x.recorder.bad=true;trace("error: invalid render target");return;}
    if(x.state==Context::Closed&&!c->savePass()){
        x.recorder.bad=true;trace("error: cannot save preceding render pass");return;
    }
    c->target=(Target*)info->framebuffer;
    x.w=c->target->w;x.h=c->target->h;
    auto ci=*info;ci.framebuffer=VkFramebuffer(&x);ci.renderPass=VkRenderPass(&x);
    // DDGR CommandBuilderVk::BeginRenderPassInner appends a private
    // rectangle list. Damage is an optimization: render the entire declared
    // renderArea, preserving all clipping and LOAD semantics. Never retain
    // the guest pointers or discard unrelated extensions.
    if(ci.pNext){
        auto hint=(const VkBaseInStructure*)ci.pNext;
        if(u32(hint->sType)==0x7ffffff8u){
            ci.pNext=hint->pNext;
            static bool observed;
            if(!__atomic_exchange_n(&observed,true,__ATOMIC_RELAXED))trace("DDGR damage regions accepted");
        }
        if(ci.pNext){rejected(27,"render_pass_extension");x.recorder.bad=true;return;}
    }
    VkClearValue empty{};
    auto pair=paired(info->renderPass);
    if(bool(pair)!=bool(c->target->second)){x.recorder.bad=true;return;}
    if(pair){
        auto route=pair->route;
        if((route.bits&31)!=(c->target->route.bits&31)||
           (route.clears()&&(!ci.pClearValues||ci.clearValueCount<((route.clears()&2)?2u:1u)))){
            x.recorder.bad=true;return;
        }
        ci.clearValueCount=1;
        if(!(route.clears()&1))ci.pClearValues=&empty;
        Context::beginPass(handle,&ci,mode);
        if(x.recorder.bad)return;
        auto data=x.recorder.b.ops[0].data;
        data[4]=route.loads()&1;data[9]=route.bits;
        if(route.clears()&2)memcpy(data+10,&info->pClearValues[1].color,16);
        return;
    }
    if(info->renderPass==VkRenderPass(2)||info->renderPass==VkRenderPass(3)){
        ci.clearValueCount=1;ci.pClearValues=&empty;
    }
    if(ci.clearValueCount>1)ci.clearValueCount=1;
    Context::beginPass(handle,&ci,mode);
    if(!x.recorder.bad&&info->renderPass==VkRenderPass(2))x.recorder.b.ops[0].data[4]=1;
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
            u32 k=0;
            for(auto p=c->first;p;p=p->next){
                while(k<p->transferEnd)c->transfers[k++].run(guest(c->device));
                auto result=p->target->render(p->recorder,p->draws,p->count);
                if(result)return result;
            }
            while(k<c->transferCount)c->transfers[k++].run(guest(c->device));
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
