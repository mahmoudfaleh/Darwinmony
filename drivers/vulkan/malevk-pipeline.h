// Included inside wsi after Command. Pipelines own copies of shader code.
// Buffer bytes are read at submit time so mapped writes after recording work.
static VkResult createBuffer(VkDevice,const VkBufferCreateInfo* ci,const VkAllocationCallbacks* cb,VkBuffer* out){
    if(cb||ci->pNext||ci->flags||!ci->size||ci->size>BlockBytes||
       ci->sharingMode!=VK_SHARING_MODE_EXCLUSIVE||
       ci->usage&~(VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT|VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|
                   VK_BUFFER_USAGE_VERTEX_BUFFER_BIT|VK_BUFFER_USAGE_INDEX_BUFFER_BIT|VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT))
        return VK_ERROR_FEATURE_NOT_PRESENT;
    *out=VkBuffer(new Buffer{u32(ci->size),ci->usage});
    return *out?VK_SUCCESS:VK_ERROR_OUT_OF_HOST_MEMORY;
}
static void destroyBuffer(VkDevice,VkBuffer b,const VkAllocationCallbacks*){delete (Buffer*)b;}
static u32 bufferAlignment(Buffer* b){
    return b->usage&(VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT|VK_BUFFER_USAGE_STORAGE_BUFFER_BIT)?16:4;
}
static void bufferRequirements(VkDevice,VkBuffer b,VkMemoryRequirements* r){
    *r={((Buffer*)b)->size,bufferAlignment((Buffer*)b),1};
}
static VkResult bindMemory(VkDevice d,VkBuffer handle,VkDeviceMemory mem,VkDeviceSize off){
    auto g=guest(d);auto b=(Buffer*)handle;
    auto m=g->find(g->memory,u64(mem));
    if(!m||m->dedicatedImage||(m->dedicatedBuffer&&(m->dedicatedBuffer!=handle||off))||b->data||off%bufferAlignment(b)||off>m->size||b->size>m->size-off)return VK_ERROR_INITIALIZATION_FAILED;
    b->data=(u8*)m->data+off;
    return VK_SUCCESS;
}
static VkResult layout(VkDevice,const VkPipelineLayoutCreateInfo* ci,const VkAllocationCallbacks* cb,VkPipelineLayout* out){
    if(!ci||!out||cb||ci->pNext||ci->flags||ci->setLayoutCount>4)return VK_ERROR_FEATURE_NOT_PRESENT;
    for(u32 i=0;i<ci->pushConstantRangeCount;i++){
        auto r=ci->pPushConstantRanges[i];
        if(r.offset>=128||r.size>128-r.offset||r.stageFlags&~17u)return VK_ERROR_FEATURE_NOT_PRESENT;
    }
    Layout l{};
    l.count=ci->setLayoutCount;
    for(u32 i=0;i<l.count;i++){
        if(!ci->pSetLayouts[i])return VK_ERROR_FEATURE_NOT_PRESENT;
        l.sets[i]=*(SetLayout*)ci->pSetLayouts[i];
    }
    *out=VkPipelineLayout(new Layout(l));
    return *out?VK_SUCCESS:VK_ERROR_OUT_OF_HOST_MEMORY;
}
static void destroyLayout(VkDevice,VkPipelineLayout l,const VkAllocationCallbacks*){delete (Layout*)l;}
static VkResult build(Guest* g,const VkGraphicsPipelineCreateInfo& ci,Program& p){
    auto v=ci.pVertexInputState;auto a=ci.pInputAssemblyState;
    auto r=ci.pRasterizationState;auto m=ci.pMultisampleState;
    auto b=ci.pColorBlendState;auto w=ci.pViewportState;
    constexpr u32 hints=VK_PIPELINE_CREATE_DISABLE_OPTIMIZATION_BIT|VK_PIPELINE_CREATE_ALLOW_DERIVATIVES_BIT|
                        VK_PIPELINE_CREATE_DERIVATIVE_BIT;
    if((ci.flags&~hints)||ci.pNext||ci.stageCount!=2||!ci.renderPass||ci.subpass||!ci.layout||
       !v||!a||!r||!m||!b||!w||a->primitiveRestartEnable||r->depthClampEnable||
       r->rasterizerDiscardEnable||r->polygonMode||r->depthBiasEnable||r->lineWidth!=1||
       m->rasterizationSamples!=VK_SAMPLE_COUNT_1_BIT||m->sampleShadingEnable||
       m->alphaToCoverageEnable||m->alphaToOneEnable||(m->pSampleMask&&!(m->pSampleMask[0]&1))||
       !b->attachmentCount||b->attachmentCount>2||!b->pAttachments||b->logicOpEnable||w->viewportCount!=1||w->scissorCount!=1||
       v->pNext||a->pNext||r->pNext||m->pNext||b->pNext||w->pNext)
        return VK_ERROR_FEATURE_NOT_PRESENT;
    p.device=VkDevice(g);p.layout=*(Layout*)ci.layout;
    auto& geo=p.geo;
    auto blend=*b->pAttachments;
    geo.topology=a->topology;geo.cull=r->cullMode;geo.front=r->frontFace;geo.mask=blend.colorWriteMask;
    if(blend.blendEnable){
        geo.blend=1;geo.srcColor=blend.srcColorBlendFactor;geo.dstColor=blend.dstColorBlendFactor;
        geo.srcAlpha=blend.srcAlphaBlendFactor;geo.dstAlpha=blend.dstAlphaBlendFactor;
        geo.colorOp=blend.colorBlendOp;geo.alphaOp=blend.alphaBlendOp;
        memcpy(geo.constants,b->blendConstants,sizeof geo.constants);
    }
    if(b->attachmentCount==2){
        geo.dual=1;
        auto& other=b->pAttachments[1];
        geo.second.mask=other.colorWriteMask;
        if(other.blendEnable){
            geo.second.blend=1;
            geo.second.srcColor=other.srcColorBlendFactor;geo.second.dstColor=other.dstColorBlendFactor;
            geo.second.srcAlpha=other.srcAlphaBlendFactor;geo.second.dstAlpha=other.dstAlphaBlendFactor;
            geo.second.colorOp=other.colorBlendOp;geo.second.alphaOp=other.alphaBlendOp;
            memcpy(geo.constants,b->blendConstants,sizeof geo.constants);
        }
    }
    if(v->vertexBindingDescriptionCount>MaxStreams||v->vertexAttributeDescriptionCount>MaxAttributes||
       (v->vertexBindingDescriptionCount&&!v->pVertexBindingDescriptions)||
       (v->vertexAttributeDescriptionCount&&!v->pVertexAttributeDescriptions))return VK_ERROR_FEATURE_NOT_PRESENT;
    u32 defined=0;
    for(u32 j=0;j<v->vertexBindingDescriptionCount;j++){
        auto b=v->pVertexBindingDescriptions[j];
        if(b.binding>=MaxStreams||(defined&(1u<<b.binding)))return VK_ERROR_FEATURE_NOT_PRESENT;
        defined|=1u<<b.binding;
        geo.streams[b.binding]={b.stride,u32(b.inputRate),0,0};
    }
    geo.attributes=v->vertexAttributeDescriptionCount;
    for(u32 j=0;j<geo.attributes;j++){
        auto a=v->pVertexAttributeDescriptions[j];
        if(a.binding>=MaxStreams||!(defined&(1u<<a.binding)))return VK_ERROR_FEATURE_NOT_PRESENT;
        if(!vertexType(a.format).bytes)return VK_ERROR_FORMAT_NOT_SUPPORTED;
        geo.attrs[j]={a.location,a.binding,u32(a.format),a.offset};
    }
    if(!geo.valid(true))return VK_ERROR_FEATURE_NOT_PRESENT;
    if(auto dyn=ci.pDynamicState)for(u32 j=0;j<dyn->dynamicStateCount;j++){
        if(dyn->pDynamicStates[j]==VK_DYNAMIC_STATE_VIEWPORT)p.dynamicView=true;
        else if(dyn->pDynamicStates[j]==VK_DYNAMIC_STATE_SCISSOR)p.dynamicClip=true;
        else return VK_ERROR_FEATURE_NOT_PRESENT;
    }
    if(!p.dynamicView){if(!w->pViewports)return VK_ERROR_FEATURE_NOT_PRESENT;p.view=*w->pViewports;}
    if(!p.dynamicClip){if(!w->pScissors)return VK_ERROR_FEATURE_NOT_PRESENT;p.clip=*w->pScissors;}
    const VkSpecializationInfo* specs[2]{};
    Slot* stages[2]{};
    for(u32 j=0;j<2;j++){
        auto& s=ci.pStages[j];
        if(s.flags||s.pNext||!s.pName||strcmp(s.pName,"main")||
           (s.stage!=VK_SHADER_STAGE_VERTEX_BIT&&s.stage!=VK_SHADER_STAGE_FRAGMENT_BIT))
            return VK_ERROR_FEATURE_NOT_PRESENT;
        specs[s.stage==VK_SHADER_STAGE_FRAGMENT_BIT]=s.pSpecializationInfo;
        stages[s.stage==VK_SHADER_STAGE_FRAGMENT_BIT]=g->find(g->modules,u64(s.module));
    }
    if(!stages[0]||!stages[1])return VK_ERROR_FEATURE_NOT_PRESENT;
    if(!p.descriptors(*stages[0],VK_SHADER_STAGE_VERTEX_BIT)||
       !p.descriptors(*stages[1],VK_SHADER_STAGE_FRAGMENT_BIT))return VK_ERROR_FEATURE_NOT_PRESENT;
    p.vs=stages[0]->size;p.fs=stages[1]->size;
    memcpy(p.code,stages[0]->data,p.vs);
    memcpy(p.code+p.vs,stages[1]->data,p.fs);
    // Replace scalar defaults in the private module copy before host validation.
    // descriptors() has already bounded instruction lengths and the ID space.
    for(u32 stage=0;stage<2;stage++)if(auto spec=specs[stage]){
        auto code=(u32*)(p.code+(stage?p.vs:0));
        u32 words=stages[stage]->size/4;
        if(spec->mapEntryCount>256||(spec->mapEntryCount&&(!spec->pMapEntries||!spec->pData)))return VK_ERROR_FEATURE_NOT_PRESENT;
        for(u32 k=0;k<spec->mapEntryCount;k++){
            auto& entry=spec->pMapEntries[k];
            if(entry.size!=4||entry.offset>spec->dataSize||entry.size>spec->dataSize-entry.offset)return VK_ERROR_FEATURE_NOT_PRESENT;
            u32 value,id=0;
            memcpy(&value,(const u8*)spec->pData+entry.offset,4);
            for(u32 i=5;i<words;){
                auto op=code+i;
                u32 n=op[0]>>16,kind=op[0]&65535;
                if(kind==71&&n==4&&op[2]==1&&op[3]==entry.constantID)id=op[1];
                if(id&&n>=3&&op[2]==id){
                    if(kind==50&&n==4){op[3]=value;id=0;break;}
                    if((kind==48||kind==49)&&n==3){op[0]=(3u<<16)|(value?48u:49u);id=0;break;}
                }
                i+=n;
            }
            if(id)return VK_ERROR_FEATURE_NOT_PRESENT;
        }
    }
    return VK_SUCCESS;
}
static VkResult pipelines(VkDevice d,VkPipelineCache cache,u32 n,const VkGraphicsPipelineCreateInfo* ci,
                          const VkAllocationCallbacks* cb,VkPipeline* out){
    memset(out,0,n*sizeof(*out));
    if(cb)return VK_ERROR_FEATURE_NOT_PRESENT;
    for(u32 i=0;i<n;i++){
        auto p=new Program{};
        if(!p)return VK_ERROR_OUT_OF_HOST_MEMORY;
        auto r=build(guest(d),ci[i],*p);
        if(r){
#ifdef MALEVK_GUEST_LOG
            static u32 rejected;
            if(__atomic_fetch_add(&rejected,1,__ATOMIC_RELAXED)<5){
                auto& c=ci[i];auto v=c.pVertexInputState;char detail[96];
                auto a=v&&v->vertexAttributeDescriptionCount?v->pVertexAttributeDescriptions:nullptr;
                snprintf(detail,sizeof detail,"err%u_flags%u_attrs%u_fmt%u_loc%u_stride%u_top%u_dyn%u",
                    unsigned(-int(r)),c.flags,v?v->vertexAttributeDescriptionCount:0,
                    a?unsigned(a->format):0,a?a->location:0,
                    v&&v->vertexBindingDescriptionCount?v->pVertexBindingDescriptions[0].stride:0,
                    c.pInputAssemblyState?unsigned(c.pInputAssemblyState->topology):0,
                    c.pDynamicState?c.pDynamicState->dynamicStateCount:0);
                trace("unsupported pipeline",detail);
                auto b=c.pColorBlendState;auto ms=c.pMultisampleState;
                snprintf(detail,sizeof detail,"attachments%u_samples%u_next%u_stages%u_pass%u_spec%u",
                    b?b->attachmentCount:0,ms?unsigned(ms->rasterizationSamples):0,
                    c.pNext?unsigned(((VkBaseInStructure*)c.pNext)->sType):0,c.stageCount,!!c.renderPass,
                    unsigned(c.stageCount==2&&(c.pStages[0].pSpecializationInfo||c.pStages[1].pSpecializationInfo)));
                trace("pipeline state",detail);
            }
#endif
            delete p;return r;
        }
        out[i]=VkPipeline(p);
    }
    return VK_SUCCESS;
}
static void destroyPipeline(VkDevice,VkPipeline p,const VkAllocationCallbacks*){delete (Program*)p;}
static VkResult begin(VkCommandBuffer cmd,const VkCommandBufferBeginInfo* ci){
    if(Context::from(cmd).socket<0){auto c=(Command*)cmd;c->discard();c->state={};c->count=c->transferCount=0;c->target=nullptr;}
    return Context::begin(cmd,ci);
}
static void bindSets(VkCommandBuffer cmd,VkPipelineBindPoint point,VkPipelineLayout layout,u32 first,
                     u32 n,const VkDescriptorSet* sets,u32 dynamic,const u32*){
    auto c=(Command*)cmd;
    if(point||dynamic||!layout||first>=4||n>4-first){c->ctx.recorder.bad=true;return;}
    for(u32 i=0;i<n;i++)c->state.sets[first+i]=(Set*)sets[i];
}
static void bindPipeline(VkCommandBuffer cmd,VkPipelineBindPoint point,VkPipeline pipeline){
    auto& ctx=Context::from(cmd);
    if(ctx.socket>=0)return Context::bind(cmd,point,pipeline);
    auto& s=((Command*)cmd)->state;
    if(point!=VK_PIPELINE_BIND_POINT_GRAPHICS||!pipeline)
        ctx.recorder.bad=true;
    else s.program=(Program*)pipeline;
}
static void bindVertices(VkCommandBuffer cmd,u32 first,u32 n,const VkBuffer* buffers,const VkDeviceSize* offsets){
    auto c=(Command*)cmd;auto& s=c->state;
    if(first>=MaxStreams||n>MaxStreams-first||!buffers||!offsets){c->ctx.recorder.bad=true;return;}
    for(u32 i=0;i<n;i++){
        auto b=(Buffer*)buffers[i];
        if(!b||!(b->usage&VK_BUFFER_USAGE_VERTEX_BUFFER_BIT)||!b->data||
           offsets[i]>=b->size){c->ctx.recorder.bad=true;return;}
        s.vertex[first+i]=b->data+offsets[i];s.vertexBytes[first+i]=b->size-offsets[i];
    }
}
static void bindIndices(VkCommandBuffer cmd,VkBuffer buffer,VkDeviceSize off,VkIndexType type){
    auto c=(Command*)cmd;auto& s=c->state;auto b=(Buffer*)buffer;
    u32 size=type==VK_INDEX_TYPE_UINT16?2:type==VK_INDEX_TYPE_UINT32?4:0;
    if(!size||!b||!(b->usage&VK_BUFFER_USAGE_INDEX_BUFFER_BIT)||!b->data||
       off>=b->size||off%size){c->ctx.recorder.bad=true;return;}
    s.indices=b->data+off;s.indexSize=size;s.count=(b->size-off)/size;
}
static void constants(VkCommandBuffer cmd,VkPipelineLayout layout,VkShaderStageFlags flags,u32 off,u32 bytes,const void* data){
    auto& x=Context::from(cmd);
    if(x.socket>=0)return Context::push(cmd,layout,flags,off,bytes,data);
    if(!flags||(flags&~17u)||off%4||bytes%4||off>=128||bytes>128-off){x.recorder.bad=true;return;}
    memcpy(x.constants+off/4,data,bytes);
}
static void viewport(VkCommandBuffer cmd,u32 first,u32 n,const VkViewport* v){
    auto& x=Context::from(cmd);
    if(x.socket>=0)return Context::viewport(cmd,first,n,v);
    if(first||n!=1||!v){x.recorder.bad=true;return;}
    auto& s=((Command*)cmd)->state;
    s.view=*v;s.hasView=true;
}
static void scissor(VkCommandBuffer cmd,u32 first,u32 n,const VkRect2D* r){
    auto& x=Context::from(cmd);
    if(x.socket>=0)return Context::scissor(cmd,first,n,r);
    if(first||n!=1||!r){x.recorder.bad=true;return;}
    auto& s=((Command*)cmd)->state;
    s.clip=*r;s.hasClip=true;
}
static void record(VkCommandBuffer cmd,u32 count,u32 instances,u32 first,u32 base,int vertexOffset,bool indexed){
    auto c=(Command*)cmd;auto& x=c->ctx;auto& s=c->state;
    if(!count||!instances)return;
    auto p=s.program;
    if(x.state!=Context::Inside||!p||
       (indexed&&(!s.indices||first>s.count||count>s.count-first))){rejected(26,"draw_binding");x.recorder.bad=true;return;}
    auto& rec=x.recorder;
    u32 slot=0;
    for(;slot<c->count;slot++){
        auto& old=c->draws[slot];
        if(old.program==p&&!memcmp(old.vertex,s.vertex,sizeof s.vertex)&&
           !memcmp(old.vertexBytes,s.vertexBytes,sizeof s.vertexBytes)&&
           old.indices==s.indices&&old.count==s.count&&old.indexSize==s.indexSize&&
           !memcmp(old.sets,s.sets,sizeof s.sets))break;
    }
    if(slot==MaxPrograms||rec.b.count+7>MaxOps){
        if(!c->resumePass()){rejected(24,"pass_continuation");rec.bad=true;return;}
        slot=0;
    }
    if(slot==c->count)c->draws[c->count++]=s;
    c->draws[slot].indexed|=indexed;
    rec.bind(slot+1);
    if((p->dynamicView&&!s.hasView)||(p->dynamicClip&&!s.hasClip)){rejected(25,"viewport_scissor");rec.bad=true;return;}
    rec.viewport(p->dynamicView?s.view:p->view);
    rec.scissor(p->dynamicClip?s.clip:p->clip);
    rec.emit(ProgramPush,x.constants,64);
    rec.emit(ProgramPushHigh,x.constants+16,64);
    u32 args[]={count,instances,first,base,u32(vertexOffset)};
    rec.emit(indexed?DrawIndexed:DrawArrays,args,sizeof args);
}
static void draw(VkCommandBuffer cmd,u32 count,u32 instances,u32 first,u32 base){
    if(Context::from(cmd).socket>=0)return Context::draw(cmd,count,instances,first,base);
    record(cmd,count,instances,first,base,0,false);
}
static void indexed(VkCommandBuffer cmd,u32 count,u32 instances,u32 first,int32_t offset,u32 base){
    record(cmd,count,instances,first,base,offset,true);
}
