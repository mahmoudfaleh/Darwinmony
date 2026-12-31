// Exercise guest recording, session negotiation, SPIR-V reflection, host
// rendering and readback. Odd dimensions expose unaligned second-plane copies.
{
    constexpr u32 width=257,height=129;
    VkImage targets[2]{};
    VkImageView views[2]{};
    VkDeviceMemory backing[2]{};
    VkAttachmentDescription attachments[2]{};
    for(u32 i=0;i<2;i++){
        auto info=im;info.pNext=nullptr;info.tiling=VK_IMAGE_TILING_OPTIMAL;
        info.initialLayout=VK_IMAGE_LAYOUT_UNDEFINED;info.extent={width,height,1};info.usage=151;
        info.format=i?VK_FORMAT_R8G8B8A8_UNORM:VK_FORMAT_R8_UNORM;
        assert(!createImage(d,&info,nullptr,&targets[i]));
        VkMemoryRequirements req{};requirements(d,targets[i],&req);
        VkMemoryAllocateInfo mi{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,nullptr,req.size,0};
        assert(!allocate(d,&mi,nullptr,&backing[i])&&!bindImage(d,targets[i],backing[i],0));
        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image=targets[i];vi.viewType=VK_IMAGE_VIEW_TYPE_2D;vi.format=info.format;
        vi.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
        assert(!view(d,&vi,nullptr,&views[i]));
        attachments[i].format=info.format;attachments[i].samples=VK_SAMPLE_COUNT_1_BIT;
        attachments[i].loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;
        attachments[i].storeOp=VK_ATTACHMENT_STORE_OP_STORE;
        attachments[i].finalLayout=VK_IMAGE_LAYOUT_GENERAL;
    }
    VkAttachmentReference refs[]={{1,VK_IMAGE_LAYOUT_GENERAL},{0,VK_IMAGE_LAYOUT_GENERAL}};
    VkAttachmentReference unused[]={{VK_ATTACHMENT_UNUSED,{}},{VK_ATTACHMENT_UNUSED,{}}};
    VkSubpassDescription sub{};
    sub.pColorAttachments=refs;sub.colorAttachmentCount=2;sub.pResolveAttachments=unused;
    VkRenderPassCreateInfo pi{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    pi.attachmentCount=2;pi.subpassCount=1;pi.pAttachments=attachments;pi.pSubpasses=&sub;
    VkRenderPass two{},read{};
    refs[0].attachment=0;
    assert(wsi::pass(d,&pi,nullptr,&two)==VK_ERROR_FEATURE_NOT_PRESENT);
    refs[0].attachment=1;
    assert(!wsi::pass(d,&pi,nullptr,&two));
    for(auto& a:attachments){a.loadOp=VK_ATTACHMENT_LOAD_OP_LOAD;a.initialLayout=VK_IMAGE_LAYOUT_GENERAL;}
    sub.pColorAttachments=refs+1;sub.colorAttachmentCount=sub.inputAttachmentCount=1;
    sub.pInputAttachments=refs;
    assert(!wsi::pass(d,&pi,nullptr,&read));
    VkFramebufferCreateInfo fi{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,nullptr,0,two,2,views,width,height,1};
    VkFramebuffer fb[2]{};
    assert(!framebuffer(d,&fi,nullptr,&fb[0]));
    fi.renderPass=read;assert(!framebuffer(d,&fi,nullptr,&fb[1]));
    MeshTest dual(d,two,guestGetDeviceProcAddr,nullptr,false,false,0,true);
    MeshTest sampleInput(d,read,guestGetDeviceProcAddr,inputLayout,true);
    auto previous=attachment.imageView;
    attachment.imageView=views[1];updateSets(d,1,&inputWrite,0,nullptr);
    Command c{};c.device=d;
    auto cb=VkCommandBuffer(&c);
    VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    assert(!wsi::begin(cb,&bi));
    VkClearValue clears[2]{};
    clears[0].color.float32[0]=0.25f;
    clears[1].color.float32[2]=clears[1].color.float32[3]=1;
    VkRenderPassBeginInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    rp.renderPass=two;rp.framebuffer=fb[0];rp.renderArea.extent={width,height};
    rp.clearValueCount=2;rp.pClearValues=clears;
    beginPass(cb,&rp,VK_SUBPASS_CONTENTS_INLINE);
    dual.draw(cb);
    VkClearAttachment patch{};patch.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;patch.colorAttachment=1;
    VkClearRect rect{{{4,4},{8,8}},0,1};
    clearAttachments(cb,1,&patch,1,&rect);
    Context::endPass(cb);
    rp.renderPass=read;rp.framebuffer=fb[1];rp.clearValueCount=0;rp.pClearValues=nullptr;
    beginPass(cb,&rp,VK_SUBPASS_CONTENTS_INLINE);
    bindSets(cb,VK_PIPELINE_BIND_POINT_GRAPHICS,sampleInput.layout,0,1,&inputSet,0,nullptr);
    sampleInput.draw(cb);
    Context::endPass(cb);assert(!endCommand(cb));
    auto bad=c.first->recorder.b;
    bad.ops[0].data[9]=3;
    assert(!valid(bad,bad.bytes(),width,height));
    int servers[2];
    for(int i=0;i<2;i++){
        int pair[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET,0,pair));
        connections[1-i]=pair[0];servers[i]=pair[1];
    }
    pending=2;
    std::thread worker([&]{
        for(int i=0;i<2;i++){
            DMsg m{};assert(d_recv(servers[i],m,nullptr)&&m.type==D_MALEMONY_LOCAL&&m.n==u32(i));
            assert(m.size==width*height&&m.seq==width*height*4);
            malemony_local(servers[i],&m);close(servers[i]);
        }
    });
    VkSubmitInfo work{VK_STRUCTURE_TYPE_SUBMIT_INFO};work.commandBufferCount=1;work.pCommandBuffers=&cb;
    assert(!submit(q,1,&work,nullptr)&&!pending);
    worker.join();
    attachment.imageView=previous;updateSets(d,1,&inputWrite,0,nullptr);
    for(auto f:fb)destroyFramebuffer(d,f,nullptr);
    destroyPass(d,two,nullptr);destroyPass(d,read,nullptr);
    for(u32 i=0;i<2;i++){
        void* data=nullptr;assert(!map(d,backing[i],0,VK_WHOLE_SIZE,0,&data));
        auto p=(u8*)data;
        if(!i){
            assert(p[6*width+6]==0&&p[64*width+64]==128&&p[64*width+192]==255);
            assert(p[width*height-1]==64);
        }else{
            assert(!memcmp(p+4*(64*width+64),"\0\xff\0\xff",4));
            assert(!memcmp(p+4*(width*height-1),"\0\0\xff\xff",4));
        }
        unmap(d,backing[i]);destroyView(d,views[i],nullptr);
        destroyImage(d,targets[i],nullptr);drop(d,backing[i],nullptr);
    }
    puts("Paired R8/RGBA8 outputs, reversed slots, independent clears and LOAD input passed");
}
