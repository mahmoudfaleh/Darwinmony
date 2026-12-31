// Combined image samplers for the RGBA8 upload path. Pools own their sets,
// while pipelines and sets keep independent copies of the binding layout.
namespace wsi {
struct SetLayout {
    u32 count=0,bindings[2]{},stages[2]{},types[2]{};
    int find(u32 key)const{
        for(u32 i=0;i<count;i++)if(bindings[i]==key)return int(i);
        return -1;
    }
};
struct Layout {u32 count=0;SetLayout sets[4]{};};
struct Set {
    SetLayout layout;
    VkImage images[2]{};
    bool allocated=false;
};
struct DescriptorPool {
    u32 limit,capacity,used;
    bool individual;
    Set sets[512];
};
static bool checkLayout(const VkDescriptorSetLayoutCreateInfo* ci,SetLayout& l){
    if(!ci||ci->flags||ci->pNext||ci->bindingCount>2||(ci->bindingCount&&!ci->pBindings))return false;
    for(u32 i=0;i<ci->bindingCount;i++){
        auto& b=ci->pBindings[i];
        if(b.binding>=1024||l.find(b.binding)>=0||b.descriptorCount!=1||
           (b.descriptorType!=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER&&
            !(b.descriptorType==VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT&&b.stageFlags==VK_SHADER_STAGE_FRAGMENT_BIT))||
           b.pImmutableSamplers||!b.stageFlags||(b.stageFlags&~17u))return false;
        l.types[i]=b.descriptorType;l.bindings[i]=b.binding;l.stages[i]=b.stageFlags;l.count++;
    }
    return true;
}
static void layoutSupport(VkDevice,const VkDescriptorSetLayoutCreateInfo* ci,VkDescriptorSetLayoutSupport* out){
    SetLayout layout{};
    out->supported=checkLayout(ci,layout);
}
static VkResult setLayout(VkDevice,const VkDescriptorSetLayoutCreateInfo* ci,const VkAllocationCallbacks* cb,VkDescriptorSetLayout* out){
    SetLayout l{};
    if(cb||!checkLayout(ci,l)){
#ifdef MALEVK_GUEST_LOG
        static u32 logged;
        if(ci&&ci->bindingCount&&ci->pBindings&&__atomic_fetch_add(&logged,1,__ATOMIC_RELAXED)<5){
            const auto& b=ci->pBindings[0];char detail[96];
            snprintf(detail,sizeof detail,"count%u_flags%u_first%u_type%u_len%u_stage%u",
                ci->bindingCount,ci->flags,b.binding,unsigned(b.descriptorType),b.descriptorCount,b.stageFlags);
            trace("unsupported descriptor layout",detail);
        }
#endif
        return VK_ERROR_FEATURE_NOT_PRESENT;
    }
    if(l.count==2&&l.bindings[0]>l.bindings[1]){
        u32* arrays[]={l.bindings,l.stages,l.types};for(auto a:arrays){u32 t=a[0];a[0]=a[1];a[1]=t;}
    }
    *out=VkDescriptorSetLayout(new SetLayout(l));
    return *out?VK_SUCCESS:VK_ERROR_OUT_OF_HOST_MEMORY;
}
static void dropSetLayout(VkDevice,VkDescriptorSetLayout l,const VkAllocationCallbacks*){delete (SetLayout*)l;}
static VkResult descriptorPool(VkDevice,const VkDescriptorPoolCreateInfo* ci,const VkAllocationCallbacks* cb,VkDescriptorPool* out){
    if(cb||ci->pNext||ci->flags&~VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT||
       !ci->maxSets||ci->maxSets>512)return VK_ERROR_FEATURE_NOT_PRESENT;
    u32 n=0;
    for(u32 i=0;i<ci->poolSizeCount;i++){
        auto& size=ci->pPoolSizes[i];
        if((size.type!=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER&&size.type!=VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT)||size.descriptorCount>4096-n)
            return VK_ERROR_FEATURE_NOT_PRESENT;
        n+=size.descriptorCount;
    }
    *out=VkDescriptorPool(new DescriptorPool{ci->maxSets,n,0,bool(ci->flags),{}});
    return *out?VK_SUCCESS:VK_ERROR_OUT_OF_HOST_MEMORY;
}
static void dropDescriptorPool(VkDevice,VkDescriptorPool p,const VkAllocationCallbacks*){delete (DescriptorPool*)p;}
static VkResult resetSets(VkDevice,VkDescriptorPool handle,VkDescriptorPoolResetFlags){
    auto p=(DescriptorPool*)handle;
    for(auto& s:p->sets)s={};
    p->used=0;return VK_SUCCESS;
}
static VkResult allocateSets(VkDevice,const VkDescriptorSetAllocateInfo* ci,VkDescriptorSet* out){
    auto p=(DescriptorPool*)ci->descriptorPool;
    if(!p||ci->pNext)return VK_ERROR_FEATURE_NOT_PRESENT;
    u32 free=0,need=0;
    for(u32 i=0;i<p->limit;i++)free+=!p->sets[i].allocated;
    if(ci->descriptorSetCount>free)return VK_ERROR_OUT_OF_POOL_MEMORY;
    for(u32 i=0;i<ci->descriptorSetCount;i++)need+=((SetLayout*)ci->pSetLayouts[i])->count;
    if(need>p->capacity-p->used)return VK_ERROR_OUT_OF_POOL_MEMORY;
    p->used+=need;
    for(u32 i=0,j=0;i<ci->descriptorSetCount;i++){
        while(p->sets[j].allocated)j++;
        auto& s=p->sets[j];s.allocated=true;s.layout=*(SetLayout*)ci->pSetLayouts[i];
        out[i]=VkDescriptorSet(&s);
    }
    return VK_SUCCESS;
}
static VkResult freeSets(VkDevice,VkDescriptorPool handle,u32 n,const VkDescriptorSet* sets){
    auto p=(DescriptorPool*)handle;
    if(!p->individual)return VK_ERROR_FEATURE_NOT_PRESENT;
    for(u32 i=0;i<n;i++)if(sets[i]){
        auto s=(Set*)sets[i];
        p->used-=s->layout.count;*s={};
    }
    return VK_SUCCESS;
}
static VkResult sampler(VkDevice,const VkSamplerCreateInfo* ci,const VkAllocationCallbacks* cb,VkSampler* out){
    if(cb||ci->pNext||ci->flags||ci->magFilter||ci->minFilter||ci->compareEnable||
       ci->anisotropyEnable||ci->unnormalizedCoordinates||
       ci->addressModeU!=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE||
       ci->addressModeV!=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE)return VK_ERROR_FEATURE_NOT_PRESENT;
    *out=VkSampler(new u32(1));return *out?VK_SUCCESS:VK_ERROR_OUT_OF_HOST_MEMORY;
}
static void dropSampler(VkDevice,VkSampler s,const VkAllocationCallbacks*){delete (u32*)s;}
static void updateSets(VkDevice d,u32 n,const VkWriteDescriptorSet* writes,u32 copies,const VkCopyDescriptorSet* copy){
    for(u32 i=0;i<n;i++){
        auto& w=writes[i];auto set=(Set*)w.dstSet;
        int j=set->layout.find(w.dstBinding);
        if(j<0)continue;
        set->images[j]=VK_NULL_HANDLE;
        if(w.descriptorType!=set->layout.types[j]||w.descriptorCount!=1||
           w.dstArrayElement||!w.pImageInfo||(w.descriptorType==VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER&&!w.pImageInfo->sampler))continue;
        auto h=VkImage(w.pImageInfo->imageView);
        if(w.descriptorType==VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT||guest(d)->image(h))set->images[j]=h;
    }
    for(u32 i=0;i<copies;i++){
        auto& c=copy[i];auto a=(Set*)c.srcSet,b=(Set*)c.dstSet;
        int x=a->layout.find(c.srcBinding),y=b->layout.find(c.dstBinding);
        if(y>=0)b->images[y]=(x>=0&&a->layout.types[x]==b->layout.types[y]&&c.descriptorCount==1&&!c.srcArrayElement&&!c.dstArrayElement)?
            a->images[x]:VK_NULL_HANDLE;
    }
}
}
