// Fragment inputs, textures and read-only buffer ranges. Pools own their sets,
// while pipelines and sets keep independent copies of the binding layout.
namespace wsi {
static bool blockType(u32 t){
    return t==VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER||t==VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
}
// DDGR uses one partially bound image table alongside scalar descriptors.
constexpr u32 TableLimit=malevk::MaxTable;
struct SetLayout {
    u32 tableSize=0,tableBinding=0;
    bool variable=false;
    u32 slots()const{return count+(tableSize?tableSize-1:0);}
    u32 count=0,bindings[MaxBindings]{},stages[MaxBindings]{},types[MaxBindings]{};
    bool matches(const SetLayout& other)const{
        if(count!=other.count||tableSize!=other.tableSize||tableBinding!=other.tableBinding||
           variable!=other.variable)return false;
        for(u32 i=0;i<count;i++)
            if(bindings[i]!=other.bindings[i]||types[i]!=other.types[i]||stages[i]!=other.stages[i])return false;
        return true;
    }
    int find(u32 key)const{
        for(u32 i=0;i<count;i++)if(bindings[i]==key)return int(i);
        return -1;
    }
};
struct Layout {u32 count=0;SetLayout sets[4]{};};
struct Set {
    SetLayout layout;
    VkImage images[MaxBindings]{};
    VkDescriptorBufferInfo buffers[MaxBindings]{};
    u32 samplers[MaxBindings]{};
    u32* tableSamplers=nullptr;
    VkImage* table=nullptr;
    u32 length=0;
    bool allocated=false;
    u32 slots()const{return layout.count+length-(layout.tableSize?1:0);}
    void reset(){free(tableSamplers);free(table);*this={};}
};
struct DescriptorPool {
    u32 limit,capacity,used;
    bool individual;
    Set** sets;
};
static bool checkLayout(const VkDescriptorSetLayoutCreateInfo* ci,SetLayout& l){
    if(!ci||(ci->flags&~VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT)||ci->bindingCount>MaxBindings||(ci->bindingCount&&!ci->pBindings))return false;
    // Synchronous submission snapshots the set after recording, including late writes.
    auto f=(const VkDescriptorSetLayoutBindingFlagsCreateInfo*)ci->pNext;
    if(ci->pNext){
        if(f->sType!=VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO||f->pNext||
           (f->bindingCount&&(f->bindingCount!=ci->bindingCount||!f->pBindingFlags)))return false;
        for(u32 i=0;i<f->bindingCount;i++)
            if(f->pBindingFlags[i]&~(VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT|
                VK_DESCRIPTOR_BINDING_UPDATE_UNUSED_WHILE_PENDING_BIT|VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT|
                VK_DESCRIPTOR_BINDING_VARIABLE_DESCRIPTOR_COUNT_BIT))return false;
    }
    for(u32 i=0;i<ci->bindingCount;i++){
        auto& b=ci->pBindings[i];
        bool variable=f&&f->bindingCount&&(f->pBindingFlags[i]&VK_DESCRIPTOR_BINDING_VARIABLE_DESCRIPTOR_COUNT_BIT);
        if(b.descriptorCount>1||variable){
            if(l.tableSize||b.descriptorType!=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER||
               b.descriptorCount>TableLimit)return false;
            l.tableSize=b.descriptorCount;l.tableBinding=b.binding;l.variable=variable;
        }
        if(b.binding>=1024||l.find(b.binding)>=0||!b.descriptorCount||
           (!blockType(b.descriptorType)&&b.descriptorType!=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER&&
            !(b.descriptorType==VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT&&b.stageFlags==VK_SHADER_STAGE_FRAGMENT_BIT))||
           b.pImmutableSamplers||!b.stageFlags||(b.stageFlags&~17u))return false;
        l.types[i]=b.descriptorType;l.bindings[i]=b.binding;l.stages[i]=b.stageFlags;l.count++;
    }
    for(u32 i=1;i<l.count;i++)for(u32 j=i;j&&l.bindings[j-1]>l.bindings[j];j--){
        u32* arrays[]={l.bindings,l.stages,l.types};
        for(auto a:arrays){u32 t=a[j-1];a[j-1]=a[j];a[j]=t;}
    }
    return !l.variable||l.bindings[l.count-1]==l.tableBinding;
}
static void layoutSupport(VkDevice,const VkDescriptorSetLayoutCreateInfo* ci,VkDescriptorSetLayoutSupport* out){
    SetLayout layout{};
    out->supported=checkLayout(ci,layout);
}
static VkResult setLayout(VkDevice,const VkDescriptorSetLayoutCreateInfo* ci,const VkAllocationCallbacks* cb,VkDescriptorSetLayout* out){
    SetLayout l{};
    bool supported=!cb&&checkLayout(ci,l);
#ifdef MALEVK_GUEST_LOG
    static u32 reported[2];
    if(ci&&ci->bindingCount&&ci->pBindings&&(!supported||ci->bindingCount>=7)&&
       __atomic_fetch_add(&reported[supported],1,__ATOMIC_RELAXED)<2){
        for(u32 i=0;i<ci->bindingCount&&i<MaxBindings;i++){
            if(i>=6&&i+3<ci->bindingCount)continue;
            auto& b=ci->pBindings[i];char detail[96];
            snprintf(detail,sizeof detail,"n%u_flags%u_binding%u_type%u_len%u_stage%u",
                ci->bindingCount,ci->flags,b.binding,unsigned(b.descriptorType),b.descriptorCount,b.stageFlags);
            trace(supported?"descriptor":"unsupported descriptor",detail);
        }
    }
#endif
    if(!supported)return VK_ERROR_FEATURE_NOT_PRESENT;
    *out=VkDescriptorSetLayout(new SetLayout(l));
    return *out?VK_SUCCESS:VK_ERROR_OUT_OF_HOST_MEMORY;
}
static void dropSetLayout(VkDevice,VkDescriptorSetLayout l,const VkAllocationCallbacks*){delete (SetLayout*)l;}
static VkResult descriptorPool(VkDevice,const VkDescriptorPoolCreateInfo* ci,const VkAllocationCallbacks* cb,VkDescriptorPool* out){
    if(cb||ci->pNext||ci->flags&~(VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT|VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT)||
       !ci->maxSets||ci->maxSets>4096||(ci->poolSizeCount&&!ci->pPoolSizes))return VK_ERROR_FEATURE_NOT_PRESENT;
    u32 n=0;
    for(u32 i=0;i<ci->poolSizeCount;i++){
        auto& size=ci->pPoolSizes[i];
        if(u32(size.type)>VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT||size.descriptorCount>~0u-n)
            return VK_ERROR_FEATURE_NOT_PRESENT;
        n+=size.descriptorCount;
    }
    auto p=new DescriptorPool{ci->maxSets,n,0,bool(ci->flags&VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT),nullptr};
    if(!p)return VK_ERROR_OUT_OF_HOST_MEMORY;
    p->sets=(Set**)calloc(p->limit,sizeof(Set*));
    if(!p->sets){delete p;return VK_ERROR_OUT_OF_HOST_MEMORY;}
    *out=VkDescriptorPool(p);return VK_SUCCESS;
}
static void dropDescriptorPool(VkDevice,VkDescriptorPool p,const VkAllocationCallbacks*){if(p){
    auto pool=(DescriptorPool*)p;
    for(u32 i=0;i<pool->limit;i++)if(auto s=pool->sets[i]){s->reset();delete s;}
    free(pool->sets);delete pool;
}}
static VkResult resetSets(VkDevice,VkDescriptorPool handle,VkDescriptorPoolResetFlags){
    auto p=(DescriptorPool*)handle;
    for(u32 i=0;i<p->limit;i++)if(auto s=p->sets[i])s->reset();
    p->used=0;return VK_SUCCESS;
}
static VkResult allocateSets(VkDevice,const VkDescriptorSetAllocateInfo* ci,VkDescriptorSet* out){
    auto p=(DescriptorPool*)ci->descriptorPool;
    auto counts=(const VkDescriptorSetVariableDescriptorCountAllocateInfo*)ci->pNext;
    if(!p||(counts&&(counts->sType!=VK_STRUCTURE_TYPE_DESCRIPTOR_SET_VARIABLE_DESCRIPTOR_COUNT_ALLOCATE_INFO||
       counts->pNext||(counts->descriptorSetCount&&(!counts->pDescriptorCounts||
       counts->descriptorSetCount!=ci->descriptorSetCount)))))return VK_ERROR_FEATURE_NOT_PRESENT;
    u32 free=0,need=0,lengths[4096]{};
    for(u32 i=0;i<p->limit;i++)free+=!p->sets[i]||!p->sets[i]->allocated;
    if(ci->descriptorSetCount>free)return VK_ERROR_OUT_OF_POOL_MEMORY;
    for(u32 i=0;i<ci->descriptorSetCount;i++){
        auto l=(SetLayout*)ci->pSetLayouts[i];
        lengths[i]=l->variable?(counts&&counts->descriptorSetCount?counts->pDescriptorCounts[i]:0):l->tableSize;
        if(lengths[i]>l->tableSize)return VK_ERROR_OUT_OF_POOL_MEMORY;
        need+=l->slots()-l->tableSize+lengths[i];
    }
    if(need>p->capacity-p->used)return VK_ERROR_OUT_OF_POOL_MEMORY;
    for(u32 i=0,j=0;i<ci->descriptorSetCount;i++){
        while(p->sets[j]&&p->sets[j]->allocated)j++;
        if(!p->sets[j])p->sets[j]=new Set{};
        if(!p->sets[j]){
            for(u32 k=0;k<i;k++){((Set*)out[k])->reset();out[k]=VK_NULL_HANDLE;}
            return VK_ERROR_OUT_OF_HOST_MEMORY;
        }
        auto& s=*p->sets[j];s.allocated=true;s.layout=*(SetLayout*)ci->pSetLayouts[i];
        s.length=lengths[i];
        if(s.length){
            s.table=(VkImage*)calloc(s.length,sizeof(VkImage));
            s.tableSamplers=(u32*)calloc(s.length,sizeof(u32));
        }
        if(s.length&&(!s.table||!s.tableSamplers)){
            s.reset();
            for(u32 k=0;k<i;k++){((Set*)out[k])->reset();out[k]=VK_NULL_HANDLE;}
            return VK_ERROR_OUT_OF_HOST_MEMORY;
        }
        out[i]=VkDescriptorSet(&s);
    }
    p->used+=need;
    return VK_SUCCESS;
}
static VkResult freeSets(VkDevice,VkDescriptorPool handle,u32 n,const VkDescriptorSet* sets){
    auto p=(DescriptorPool*)handle;
    if(!p->individual)return VK_ERROR_FEATURE_NOT_PRESENT;
    for(u32 i=0;i<n;i++)if(sets[i]){
        auto s=(Set*)sets[i];
        p->used-=s->slots();s->reset();
    }
    return VK_SUCCESS;
}
static VkResult sampler(VkDevice,const VkSamplerCreateInfo* ci,const VkAllocationCallbacks* cb,VkSampler* out){
    if(!ci||!out||cb||ci->pNext||ci->flags||u32(ci->magFilter)>1||u32(ci->minFilter)>1||
       ci->compareEnable||ci->anisotropyEnable||ci->unnormalizedCoordinates||
       u32(ci->addressModeU)>3||u32(ci->addressModeV)>3||u32(ci->mipmapMode)>1||
       u32(ci->borderColor)>5)return VK_ERROR_FEATURE_NOT_PRESENT;
    // Immutable token. Only mip zero exists in the inline transport.
    u32 mode=u32(ci->magFilter)|(u32(ci->minFilter)<<1)|(u32(ci->addressModeU)<<2)|
             (u32(ci->addressModeV)<<4)|(u32(ci->mipmapMode)<<6)|(u32(ci->borderColor)/2<<7);
    *out=VkSampler(u64(mode)+1);return VK_SUCCESS;
}
static void dropSampler(VkDevice,VkSampler s,const VkAllocationCallbacks*){}
static void updateSets(VkDevice d,u32 n,const VkWriteDescriptorSet* writes,u32 copies,const VkCopyDescriptorSet* copy){
    for(u32 i=0;i<n;i++){
        auto& w=writes[i];auto set=(Set*)w.dstSet;
        int j=set->layout.find(w.dstBinding);
        if(j<0)continue;
        if(set->layout.tableSize&&w.dstBinding==set->layout.tableBinding){
            if(w.descriptorType!=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER||!w.pImageInfo||
               w.dstArrayElement>=set->length||w.descriptorCount>set->length-w.dstArrayElement)continue;
            for(u32 k=0;k<w.descriptorCount;k++){
                auto& info=w.pImageInfo[k];
                set->tableSamplers[w.dstArrayElement+k]=info.sampler?u32(u64(info.sampler)-1):0;
                set->table[w.dstArrayElement+k]=info.sampler?VkImage(info.imageView):VK_NULL_HANDLE;
            }
            continue;
        }
        if(blockType(set->layout.types[j])){
            set->buffers[j]={};
            if(w.descriptorType==set->layout.types[j]&&w.descriptorCount==1&&!w.dstArrayElement&&w.pBufferInfo)
                set->buffers[j]=*w.pBufferInfo;
            continue;
        }
        set->images[j]=VK_NULL_HANDLE;
        if(w.descriptorType!=set->layout.types[j]||w.descriptorCount!=1||
           w.dstArrayElement||!w.pImageInfo||(w.descriptorType==VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER&&!w.pImageInfo->sampler))continue;
        if(w.descriptorType==VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER)
            set->samplers[j]=u32(u64(w.pImageInfo->sampler)-1);
        auto h=VkImage(w.pImageInfo->imageView);
        if(w.descriptorType==VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT||guest(d)->resource(h))set->images[j]=h;
    }
    for(u32 i=0;i<copies;i++){
        auto& c=copy[i];auto a=(Set*)c.srcSet,b=(Set*)c.dstSet;
        int x=a->layout.find(c.srcBinding),y=b->layout.find(c.dstBinding);
        if(y<0||x<0||a->layout.types[x]!=b->layout.types[y])continue;
        if(a->layout.types[x]==VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER){
            bool src=a->layout.tableSize&&a->layout.tableBinding==c.srcBinding;
            bool dst=b->layout.tableSize&&b->layout.tableBinding==c.dstBinding;
            u32 an=src?a->length:1,bn=dst?b->length:1;
            if(c.srcArrayElement>=an||c.dstArrayElement>=bn||c.descriptorCount>an-c.srcArrayElement||
               c.descriptorCount>bn-c.dstArrayElement)continue;
            memmove((dst?b->tableSamplers:&b->samplers[y])+c.dstArrayElement,
                    (src?a->tableSamplers:&a->samplers[x])+c.srcArrayElement,c.descriptorCount*sizeof(u32));
            memmove((dst?b->table:&b->images[y])+c.dstArrayElement,
                    (src?a->table:&a->images[x])+c.srcArrayElement,c.descriptorCount*sizeof(VkImage));
            continue;
        }
        if(c.descriptorCount!=1||c.srcArrayElement||c.dstArrayElement)continue;
        b->images[y]=a->images[x];b->buffers[y]=a->buffers[x];
    }
}
}
