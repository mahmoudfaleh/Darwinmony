// Exercise the guest loader, DDGR's begin-pass chain, the renderer socket
// and the returned pixels. This never attaches a layer or signals first frame.
static int check_frame(PFN_vkGetDeviceProcAddr proc,VkDevice d,VkQueue q){
#define LOAD_FRAME(name) PFN_vk##name name=(PFN_vk##name)proc(d,"vk" #name); if(!name)return 30;
    LOAD_FRAME(CreateImage)
    LOAD_FRAME(GetImageMemoryRequirements)
    LOAD_FRAME(AllocateMemory)
    LOAD_FRAME(BindImageMemory)
    LOAD_FRAME(CreateImageView)
    LOAD_FRAME(CreateRenderPass)
    LOAD_FRAME(CreateFramebuffer)
    LOAD_FRAME(CreateCommandPool)
    LOAD_FRAME(AllocateCommandBuffers)
    LOAD_FRAME(BeginCommandBuffer)
    LOAD_FRAME(CmdBeginRenderPass)
    LOAD_FRAME(CmdClearAttachments)
    LOAD_FRAME(CmdEndRenderPass)
    LOAD_FRAME(EndCommandBuffer)
    LOAD_FRAME(QueueSubmit)
    LOAD_FRAME(QueueWaitIdle)
    LOAD_FRAME(MapMemory)
    LOAD_FRAME(UnmapMemory)
    LOAD_FRAME(DestroyCommandPool)
    LOAD_FRAME(DestroyFramebuffer)
    LOAD_FRAME(DestroyRenderPass)
    LOAD_FRAME(DestroyImageView)
    LOAD_FRAME(DestroyImage)
    LOAD_FRAME(FreeMemory)
#undef LOAD_FRAME
    VkImage image=VK_NULL_HANDLE;
    VkDeviceMemory memory=VK_NULL_HANDLE;
    VkImageView view=VK_NULL_HANDLE;
    VkRenderPass pass=VK_NULL_HANDLE;
    VkFramebuffer fb=VK_NULL_HANDLE;
    VkCommandPool pool=VK_NULL_HANDLE;
    VkCommandBuffer cmd=VK_NULL_HANDLE;
    int stage=31;
    do{
        VkImageCreateInfo im={VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        im.imageType=VK_IMAGE_TYPE_2D;im.format=VK_FORMAT_R8G8B8A8_UNORM;
        im.extent.width=im.extent.height=232;im.extent.depth=1;
        im.mipLevels=im.arrayLayers=1;im.samples=VK_SAMPLE_COUNT_1_BIT;
        im.usage=VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT|
            VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT;
        if(CreateImage(d,&im,NULL,&image))break;
        VkMemoryRequirements req;
        GetImageMemoryRequirements(d,image,&req);
        VkMemoryAllocateInfo alloc={VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,NULL,req.size,0};
        if(!(req.memoryTypeBits&1)||req.size<232*232*4||AllocateMemory(d,&alloc,NULL,&memory)||
           BindImageMemory(d,image,memory,0))break;
        VkImageViewCreateInfo vi={VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image=image;vi.viewType=VK_IMAGE_VIEW_TYPE_2D;vi.format=im.format;
        vi.subresourceRange.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
        vi.subresourceRange.levelCount=vi.subresourceRange.layerCount=1;
        if(CreateImageView(d,&vi,NULL,&view))break;
        stage=32;
        VkAttachmentDescription a={0};
        a.format=im.format;a.samples=im.samples;a.loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;
        a.storeOp=VK_ATTACHMENT_STORE_OP_STORE;a.finalLayout=VK_IMAGE_LAYOUT_GENERAL;
        VkAttachmentReference ref={0,VK_IMAGE_LAYOUT_GENERAL};
        VkSubpassDescription sub={0};
        sub.colorAttachmentCount=sub.inputAttachmentCount=1;
        sub.pColorAttachments=sub.pInputAttachments=&ref;
        VkRenderPassCreateInfo pi={VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        pi.attachmentCount=pi.subpassCount=1;pi.pAttachments=&a;pi.pSubpasses=&sub;
        if(CreateRenderPass(d,&pi,NULL,&pass))break;
        VkFramebufferCreateInfo fi={VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,NULL,0,pass,1,&view,232,232,1};
        if(CreateFramebuffer(d,&fi,NULL,&fb))break;
        stage=33;
        VkCommandPoolCreateInfo poolInfo={VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        if(CreateCommandPool(d,&poolInfo,NULL,&pool))break;
        VkCommandBufferAllocateInfo ai={VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,NULL,pool,VK_COMMAND_BUFFER_LEVEL_PRIMARY,1};
        VkCommandBufferBeginInfo begin={VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        if(AllocateCommandBuffers(d,&ai,&cmd)||BeginCommandBuffer(cmd,&begin))break;
        VkClearRect rect={{{17,19},{48,50}},0,1};
        struct Damage {VkStructureType type;const void* next;uint32_t count;const VkRect2D* rects;};
        struct Damage damage={(VkStructureType)0x7ffffff8,NULL,1,&rect.rect};
        VkClearValue red={0};
        red.color.float32[0]=red.color.float32[3]=1;
        VkRenderPassBeginInfo rp={VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,&damage,pass,fb,{{0,0},{232,232}},1,&red};
        CmdBeginRenderPass(cmd,&rp,VK_SUBPASS_CONTENTS_INLINE);
        VkClearAttachment green={0};green.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;
        green.clearValue.color.float32[1]=green.clearValue.color.float32[3]=1;
        CmdClearAttachments(cmd,1,&green,1,&rect);
        CmdEndRenderPass(cmd);
        stage=34;
        if(EndCommandBuffer(cmd))break;
        stage=35;
        VkSubmitInfo batch={VK_STRUCTURE_TYPE_SUBMIT_INFO};
        batch.commandBufferCount=1;batch.pCommandBuffers=&cmd;
        if(QueueSubmit(q,1,&batch,VK_NULL_HANDLE)||QueueWaitIdle(q))break;
        stage=36;
        void* data=NULL;
        if(MapMemory(d,memory,0,req.size,0,&data))break;
        // Malemony's guest image backing is packed and host coherent.
        unsigned char* p=(unsigned char*)data;
        if(!memcmp(p,"\xff\0\0\xff",4)&&!memcmp(p+4*(19*232+17),"\0\xff\0\xff",4)&&
           !memcmp(p+4*(68*232+64),"\0\xff\0\xff",4)&&!memcmp(p+4*(69*232+65),"\xff\0\0\xff",4))stage=0;
        UnmapMemory(d,memory);
    }while(0);
    if(pool)DestroyCommandPool(d,pool,NULL);
    if(fb)DestroyFramebuffer(d,fb,NULL);
    if(pass)DestroyRenderPass(d,pass,NULL);
    if(view)DestroyImageView(d,view,NULL);
    if(image)DestroyImage(d,image,NULL);
    if(memory)FreeMemory(d,memory,NULL);
    return stage;
}
