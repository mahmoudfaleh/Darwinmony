// Coherent guest memory operations, executed in queue order at submission.
// Preserve transfer order across render pass boundaries and snapshot at submission.
static VkResult endCommand(VkCommandBuffer cmd){
    auto& x=Context::from(cmd);
    if(x.socket<0&&x.state==Context::Recording&&!x.recorder.bad){
        x.state=Context::Executable;
        return VK_SUCCESS;
    }
    return Context::end(cmd);
}
static bool addTransfer(Command* c,Transfer transfer){
    if(c->ctx.state==Context::Closed&&!c->savePass()){
        c->ctx.recorder.bad=true;return false;
    }
    if(c->ctx.state!=Context::Recording||c->transferCount>=64){
        c->ctx.recorder.bad=true;return false;
    }
    c->transfers[c->transferCount++]=transfer;return true;
}
static void fill(VkCommandBuffer cmd,VkBuffer handle,VkDeviceSize off,VkDeviceSize size,u32 pattern){
    auto c=(Command*)cmd;
    auto b=(Buffer*)handle;
    if(!b||!b->data||!(b->usage&VK_BUFFER_USAGE_TRANSFER_DST_BIT)||off%4||off>=b->size){
        c->ctx.recorder.bad=true;return;
    }
    if(size==VK_WHOLE_SIZE)size=(b->size-off)&~3ull;
    if(size%4||size>b->size-off){c->ctx.recorder.bad=true;return;}
    addTransfer(c,{b->data+off,nullptr,u32(size),1,0,0,pattern});
}
static void copyBuffer(VkCommandBuffer cmd,VkBuffer src,VkBuffer dst,u32 n,const VkBufferCopy* regions){
    auto c=(Command*)cmd;
    auto a=(Buffer*)src,b=(Buffer*)dst;
    if(!a||!b||!a->data||!b->data||!(a->usage&VK_BUFFER_USAGE_TRANSFER_SRC_BIT)||
       !(b->usage&VK_BUFFER_USAGE_TRANSFER_DST_BIT)){c->ctx.recorder.bad=true;return;}
    for(u32 j=0;j<n;j++){
        auto& r=regions[j];
        if(r.srcOffset>a->size||r.dstOffset>b->size||r.size>a->size-r.srcOffset||r.size>b->size-r.dstOffset){
            c->ctx.recorder.bad=true;return;
        }
        if(!addTransfer(c,{b->data+r.dstOffset,a->data+r.srcOffset,u32(r.size),1}))return;
    }
}
static u8* imageBytes(Command* c,VkImage image,u32 usage,u32& w,u32& h,u32& pitch,u32& bpp){
    auto g=guest(c->device);
    auto i=g->image(image);
    if(!i&&image)for(auto& m:g->imports){
        if(!m.token||m.dedicated!=image||!(m.targetUsage&usage))continue;
        if(m.nv12||m.format!=VK_FORMAT_R8G8B8A8_UNORM||m.stride<4ull*m.width||
           u64(m.stride)*m.height>m.length)return nullptr;
        if(!m.mapping){
            int prot=PROT_READ|((m.targetUsage&VK_IMAGE_USAGE_TRANSFER_DST_BIT)?PROT_WRITE:0);
            void* data=mmap(nullptr,m.length,prot,MAP_SHARED,m.fd,0);
            if(data==MAP_FAILED)return nullptr;
            m.mapping=data;
        }
        w=m.width;h=m.height;pitch=m.stride;bpp=4;
        return (u8*)m.mapping;
    }
    if(!i||i->nv12||!(i->usage&usage))return nullptr;
    w=i->w;h=i->h;bpp=i->bpp();
    return g->pixels(i,pitch);
}
static void copyImage(VkCommandBuffer cmd,VkImage src,VkImageLayout from,VkImage dst,VkImageLayout to,
                      u32 n,const VkImageCopy* regions){
    auto c=(Command*)cmd;
    u32 sw,sh,sp,sb,dw,dh,dp,db;
    auto a=imageBytes(c,src,VK_IMAGE_USAGE_TRANSFER_SRC_BIT,sw,sh,sp,sb);
    auto b=imageBytes(c,dst,VK_IMAGE_USAGE_TRANSFER_DST_BIT,dw,dh,dp,db);
    if(!a||!b||sb!=db||!regions||!n||
       (from!=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL&&from!=VK_IMAGE_LAYOUT_GENERAL)||
       (to!=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL&&to!=VK_IMAGE_LAYOUT_GENERAL)){
        trace("error: unsupported image copy endpoints");c->ctx.recorder.bad=true;return;
    }
    auto fits=[](VkImageSubresourceLayers sub,VkOffset3D off,VkExtent3D extent,u32 w,u32 h){
        return sub.aspectMask==VK_IMAGE_ASPECT_COLOR_BIT&&!sub.mipLevel&&!sub.baseArrayLayer&&sub.layerCount==1&&
            !off.z&&extent.depth==1&&validArea(off.x,off.y,extent.width,extent.height,w,h);
    };
    for(u32 i=0;i<n;i++){
        const auto& r=regions[i];
        if(!fits(r.srcSubresource,r.srcOffset,r.extent,sw,sh)||!fits(r.dstSubresource,r.dstOffset,r.extent,dw,dh)){
            c->ctx.recorder.bad=true;return;
        }
        if(!addTransfer(c,{b+r.dstOffset.y*dp+r.dstOffset.x*db,a+r.srcOffset.y*sp+r.srcOffset.x*sb,
                           r.extent.width*sb,r.extent.height,dp,sp}))return;
    }
}
static bool blueFirst(Guest* g,VkImage image){
    auto i=g->image(image);
    return i&&i->format==VK_FORMAT_B8G8R8A8_UNORM;
}
static void clearImage(VkCommandBuffer cmd,VkImage image,VkImageLayout layout,const VkClearColorValue* color,
                       u32 n,const VkImageSubresourceRange* ranges){
    auto c=(Command*)cmd;u32 w,h,pitch,bpp;
    auto ptr=imageBytes(c,image,VK_IMAGE_USAGE_TRANSFER_DST_BIT,w,h,pitch,bpp);
    if(!ptr||n!=1||!color||!ranges||ranges->aspectMask!=VK_IMAGE_ASPECT_COLOR_BIT||
       ranges->baseArrayLayer||ranges->baseMipLevel||
       (ranges->layerCount!=1&&ranges->layerCount!=VK_REMAINING_ARRAY_LAYERS)||
       (ranges->levelCount!=1&&ranges->levelCount!=VK_REMAINING_MIP_LEVELS)||
       (layout!=VK_IMAGE_LAYOUT_GENERAL&&layout!=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL)){
        c->ctx.recorder.bad=true;return;
    }
    u32 pixel=0;
    for(u32 j=0;j<4;j++){
        float f=color->float32[j];
        pixel|=(!(f>0)?0u:f>=1?255u:u32(f*255+0.5f))<<(j*8);
    }
    if(bpp==1)pixel=(pixel&255)*0x01010101u;
    if(blueFirst(guest(c->device),image))
        pixel=(pixel&0xff00ff00u)|((pixel&255)<<16)|((pixel>>16)&255);
    addTransfer(c,{ptr,nullptr,w*bpp,h,pitch,0,pixel});
}
static void regionCopy(VkCommandBuffer cmd,VkImage image,VkBuffer handle,u32 n,const VkBufferImageCopy* regions,bool upload){
    auto c=(Command*)cmd;auto b=(Buffer*)handle;u32 w,h,pitch,bpp;
    auto ptr=imageBytes(c,image,upload?VK_IMAGE_USAGE_TRANSFER_DST_BIT:VK_IMAGE_USAGE_TRANSFER_SRC_BIT,w,h,pitch,bpp);
    if(!ptr||!b||!b->data||!(b->usage&(upload?VK_BUFFER_USAGE_TRANSFER_SRC_BIT:VK_BUFFER_USAGE_TRANSFER_DST_BIT))){
        c->ctx.recorder.bad=true;return;
    }
    for(u32 j=0;j<n;j++){
        auto& r=regions[j];auto sub=r.imageSubresource;
        u32 x=r.imageOffset.x,y=r.imageOffset.y,width=r.imageExtent.width,height=r.imageExtent.height;
        u32 row=r.bufferRowLength?r.bufferRowLength:width;
        if(sub.aspectMask!=VK_IMAGE_ASPECT_COLOR_BIT||sub.mipLevel||sub.baseArrayLayer||sub.layerCount!=1||
           r.imageOffset.z||r.imageExtent.depth!=1||x>=w||y>=h||!width||!height||width>w-x||height>h-y||
           row<width||row>0x3fffffff||r.bufferOffset>b->size||bpp*(u64(row)*(height-1)+width)>b->size-r.bufferOffset){
            c->ctx.recorder.bad=true;return;
        }
        auto pixels=ptr+y*pitch+x*bpp;auto bytes=b->data+r.bufferOffset;
        if(!addTransfer(c,{upload?pixels:bytes,upload?bytes:pixels,width*bpp,height,
                           upload?pitch:row*bpp,upload?row*bpp:pitch}))return;
    }
}
static void readImage(VkCommandBuffer cmd,VkImage src,VkImageLayout,VkBuffer dst,u32 n,const VkBufferImageCopy* r){
    regionCopy(cmd,src,dst,n,r,false);
}
static void writeImage(VkCommandBuffer cmd,VkBuffer src,VkImage dst,VkImageLayout,u32 n,const VkBufferImageCopy* r){
    regionCopy(cmd,dst,src,n,r,true);
}
static void updateBuffer(VkCommandBuffer cmd,VkBuffer handle,VkDeviceSize off,VkDeviceSize size,const void* data){
    auto c=(Command*)cmd;
    auto b=(Buffer*)handle;
    if(!data||!b||!b->data||!(b->usage&VK_BUFFER_USAGE_TRANSFER_DST_BIT)||!size||size>65536||
       off%4||size%4||off>=b->size||size>b->size-off){c->ctx.recorder.bad=true;return;}
    auto copy=(u8*)malloc(size);
    if(!copy){c->ctx.recorder.bad=true;return;}
    memcpy(copy,data,size);
    Transfer transfer{b->data+off,copy,u32(size),1};
    transfer.owned=true;
    if(!addTransfer(c,transfer))free(copy);
}
static void blitImage(VkCommandBuffer cmd,VkImage src,VkImageLayout from,VkImage dst,VkImageLayout to,
                      u32 n,const VkImageBlit* regions,VkFilter filter){
    auto c=(Command*)cmd;
    u32 sw,sh,sp,sb,dw,dh,dp,db;
    auto a=imageBytes(c,src,VK_IMAGE_USAGE_TRANSFER_SRC_BIT,sw,sh,sp,sb);
    auto b=imageBytes(c,dst,VK_IMAGE_USAGE_TRANSFER_DST_BIT,dw,dh,dp,db);
    if(!a||!b||!regions||!n||(filter!=VK_FILTER_NEAREST&&filter!=VK_FILTER_LINEAR)||
       (from!=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL&&from!=VK_IMAGE_LAYOUT_GENERAL)||
       (to!=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL&&to!=VK_IMAGE_LAYOUT_GENERAL)){
        c->ctx.recorder.bad=true;return;
    }
    auto fits=[](VkImageSubresourceLayers layer,const VkOffset3D* p,u32 w,u32 h){
        return layer.aspectMask==VK_IMAGE_ASPECT_COLOR_BIT&&!layer.mipLevel&&!layer.baseArrayLayer&&layer.layerCount==1&&
            !p[0].z&&p[1].z==1&&p[0].x!=p[1].x&&p[0].y!=p[1].y&&
            u32(p[0].x)<=w&&u32(p[1].x)<=w&&u32(p[0].y)<=h&&u32(p[1].y)<=h;
    };
    auto g=guest(c->device);
    for(u32 i=0;i<n;i++){
        const auto& r=regions[i];
        if(!fits(r.srcSubresource,r.srcOffsets,sw,sh)||!fits(r.dstSubresource,r.dstOffsets,dw,dh)){
            c->ctx.recorder.bad=true;return;
        }
        Transfer transfer{b,a,0,0,dp,sp};
        transfer.blit={r,sw,sh,sb,db,blueFirst(g,src),
            blueFirst(g,dst),filter==VK_FILTER_LINEAR};
        if(!addTransfer(c,transfer))return;
    }
}
static void clearAttachments(VkCommandBuffer cmd,u32 count,const VkClearAttachment* a,u32 n,const VkClearRect* rects){
    auto& x=Context::from(cmd);
    if(x.state!=Context::Inside||!a||!count||count>2||!rects||!n||n>MaxOps/count){
        x.recorder.bad=true;return;
    }
    Route route{x.recorder.b.ops[0].data[9]};
    for(u32 j=0;j<count;j++){
        if(a[j].aspectMask!=VK_IMAGE_ASPECT_COLOR_BIT||a[j].colorAttachment>=route.colors()){
            x.recorder.bad=true;return;
        }
        for(u32 i=0;i<n;i++){
            auto& r=rects[i];
            if(r.baseArrayLayer||r.layerCount!=1){x.recorder.bad=true;return;}
            u32 data[9]={u32(r.rect.offset.x),u32(r.rect.offset.y),r.rect.extent.width,r.rect.extent.height};
            memcpy(data+4,&a[j].clearValue.color,16);data[8]=a[j].colorAttachment;
            x.recorder.emit(ClearRect,data,sizeof data);
        }
    }
}
