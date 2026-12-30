// Semaphore payloads for the synchronous bridge. A temporary import
// shadows the permanent payload until the first wait or SYNC_FD export.
static constexpr auto syncFd=VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_SYNC_FD_BIT;
struct SemaphoreState {
    Sync permanent;
    bool timeline=false;
    uint64_t value=0;
    uint64_t counter()const{return __atomic_load_n(&value,__ATOMIC_ACQUIRE);}
    bool advance(uint64_t next){
        auto old=counter();
        while(old<next){
            if(__atomic_compare_exchange_n(&value,&old,next,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))return true;
        }
        return false;
    }
    bool exportable=false,temporary=false;
    int fd=-1;
    void discard(){
        if(fd>=0)close(fd);
        fd=-1;temporary=false;
    }
    ~SemaphoreState(){discard();}
    bool available(){
        if(timeline)return false;
        if(!temporary)return permanent.get();
        if(fd<0)return true;
        int copy=fcntl(fd,F_DUPFD_CLOEXEC,0);
        return copy>=0&&ready(copy);
    }
    void consume(){
        if(temporary)discard();
        else permanent.set(false);
    }
};
static void semaphoreProperties(VkPhysicalDevice,const VkPhysicalDeviceExternalSemaphoreInfo* info,
                                VkExternalSemaphoreProperties* out){
    out->exportFromImportedHandleTypes=out->compatibleHandleTypes=out->externalSemaphoreFeatures=0;
    if(info->handleType!=syncFd)return;
    for(auto p=(const VkBaseInStructure*)info->pNext;p;p=p->pNext)
        if(p->sType==VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO&&
           ((const VkSemaphoreTypeCreateInfo*)p)->semaphoreType!=VK_SEMAPHORE_TYPE_BINARY)return;
    out->exportFromImportedHandleTypes=out->compatibleHandleTypes=syncFd;
    out->externalSemaphoreFeatures=VK_EXTERNAL_SEMAPHORE_FEATURE_IMPORTABLE_BIT|VK_EXTERNAL_SEMAPHORE_FEATURE_EXPORTABLE_BIT;
}
static VkResult semaphore(VkDevice,const VkSemaphoreCreateInfo* ci,const VkAllocationCallbacks* cb,VkSemaphore* out){
    if(cb||ci->flags)return VK_ERROR_FEATURE_NOT_PRESENT;
    bool exportable=false;
    const VkSemaphoreTypeCreateInfo* type=nullptr;
    for(auto p=(const VkBaseInStructure*)ci->pNext;p;p=p->pNext){
        if(p->sType==VK_STRUCTURE_TYPE_EXPORT_SEMAPHORE_CREATE_INFO){
            auto mask=((const VkExportSemaphoreCreateInfo*)p)->handleTypes;
            if(mask&~syncFd)return VK_ERROR_FEATURE_NOT_PRESENT;
            exportable=mask!=0;
        }else if(p->sType==VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO&&!type){
            type=(const VkSemaphoreTypeCreateInfo*)p;
            if(type->semaphoreType!=VK_SEMAPHORE_TYPE_BINARY&&type->semaphoreType!=VK_SEMAPHORE_TYPE_TIMELINE)
                return VK_ERROR_FEATURE_NOT_PRESENT;
        }else return VK_ERROR_FEATURE_NOT_PRESENT;
    }
    bool timeline=type&&type->semaphoreType==VK_SEMAPHORE_TYPE_TIMELINE;
    if(timeline&&exportable)return VK_ERROR_INVALID_EXTERNAL_HANDLE;
    auto s=new SemaphoreState{};
    if(!s)return VK_ERROR_OUT_OF_HOST_MEMORY;
    s->exportable=exportable;
    s->timeline=timeline;
    if(timeline)s->value=type->initialValue;
    *out=VkSemaphore(s);return VK_SUCCESS;
}
static void destroySemaphore(VkDevice,VkSemaphore s,const VkAllocationCallbacks*){delete (SemaphoreState*)s;}
static VkResult importSemaphore(VkDevice,const VkImportSemaphoreFdInfoKHR* info){
    if(!info||!info->semaphore||info->handleType!=syncFd||info->flags!=VK_SEMAPHORE_IMPORT_TEMPORARY_BIT||
       info->pNext||info->fd< -1||(info->fd>=0&&fcntl(info->fd,F_GETFD)<0))return VK_ERROR_INVALID_EXTERNAL_HANDLE;
    auto s=(SemaphoreState*)info->semaphore;
    if(s->timeline)return VK_ERROR_INVALID_EXTERNAL_HANDLE;
    s->discard();s->temporary=true;s->fd=info->fd;
    return VK_SUCCESS;
}
static VkResult exportSemaphore(VkDevice,const VkSemaphoreGetFdInfoKHR* info,int* out){
    if(!info||!out||!info->semaphore||info->pNext||info->handleType!=syncFd)return VK_ERROR_INVALID_EXTERNAL_HANDLE;
    auto s=(SemaphoreState*)info->semaphore;
    if(!s->exportable||(!s->temporary&&!s->permanent.get()))return VK_ERROR_INVALID_EXTERNAL_HANDLE;
    // -1 is Vulkan's already-signaled sync file. An imported fd instead
    // transfers directly to the caller, preserving any outstanding wait.
    *out=s->fd;s->fd=-1;s->consume();
    return VK_SUCCESS;
}
static bool consume(u32 n,const VkSemaphore* sem){
    for(u32 j=0;j<n;j++)if(!((SemaphoreState*)sem[j])->available())return false;
    for(u32 j=0;j<n;j++)((SemaphoreState*)sem[j])->consume();
    return true;
}
static void signal(VkSemaphore sem,VkFence f){
    if(sem)((SemaphoreState*)sem)->permanent.set(true);
    if(f)((Sync*)f)->set(true);
}
static VkResult counterValue(VkDevice,VkSemaphore handle,uint64_t* out){
    auto s=(SemaphoreState*)handle;
    if(!s||!s->timeline||!out)return VK_ERROR_INITIALIZATION_FAILED;
    *out=s->counter();
    return VK_SUCCESS;
}
static VkResult signalValue(VkDevice,const VkSemaphoreSignalInfo* info){
    if(!info||info->pNext||!info->semaphore)return VK_ERROR_INITIALIZATION_FAILED;
    auto s=(SemaphoreState*)info->semaphore;
    return s->timeline&&s->advance(info->value)?VK_SUCCESS:VK_ERROR_INITIALIZATION_FAILED;
}
static VkResult waitValues(VkDevice,const VkSemaphoreWaitInfo* info,uint64_t timeout){
    if(!info||info->pNext||!info->semaphoreCount||!info->pSemaphores||!info->pValues||
       (info->flags&~VK_SEMAPHORE_WAIT_ANY_BIT))return VK_ERROR_INITIALIZATION_FAILED;
    const auto start=now();
    for(;;){
        u32 done=0;
        for(u32 i=0;i<info->semaphoreCount;i++){
            auto s=(SemaphoreState*)info->pSemaphores[i];
            if(!s||!s->timeline)return VK_ERROR_INITIALIZATION_FAILED;
            if(s->counter()>=info->pValues[i])done++;
        }
        if(done==info->semaphoreCount||(done&&info->flags))return VK_SUCCESS;
        if(now()-start>=timeout)return VK_TIMEOUT;
        usleep(100);
    }
}
// Timeline arrays use the same indices as the full binary + timeline lists.
// Check the whole batch before consuming any temporary binary payloads.
static VkResult beginBatch(const VkSubmitInfo& b,const VkTimelineSemaphoreSubmitInfo*& values){
    values=(const VkTimelineSemaphoreSubmitInfo*)b.pNext;
    if(values&&(values->sType!=VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO||values->pNext))
        return VK_ERROR_FEATURE_NOT_PRESENT;
    if((b.waitSemaphoreCount&&!b.pWaitSemaphores)||(b.signalSemaphoreCount&&!b.pSignalSemaphores))
        return VK_ERROR_INITIALIZATION_FAILED;
    for(u32 i=0;i<b.signalSemaphoreCount;i++){
        auto s=(SemaphoreState*)b.pSignalSemaphores[i];
        if(!s)return VK_ERROR_INITIALIZATION_FAILED;
        if(s->timeline&&(!values||values->signalSemaphoreValueCount!=b.signalSemaphoreCount||
           !values->pSignalSemaphoreValues||values->pSignalSemaphoreValues[i]<=s->counter()))
            return VK_ERROR_INITIALIZATION_FAILED;
    }
    auto start=now();
    for(u32 i=0;i<b.waitSemaphoreCount;i++){
        auto s=(SemaphoreState*)b.pWaitSemaphores[i];
        if(!s)return VK_ERROR_INITIALIZATION_FAILED;
        if(!s->timeline){
            if(!s->available())return VK_ERROR_FEATURE_NOT_PRESENT;
            continue;
        }
        if(!values||values->waitSemaphoreValueCount!=b.waitSemaphoreCount||!values->pWaitSemaphoreValues)
            return VK_ERROR_INITIALIZATION_FAILED;
        // The bridge is synchronous. Bound outstanding waits as for native
        // fences, so a vanished producer cannot hang the renderer forever.
        while(s->counter()<values->pWaitSemaphoreValues[i]){
            if(now()-start>=10000000000ull)return VK_ERROR_DEVICE_LOST;
            usleep(100);
        }
    }
    for(u32 i=0;i<b.waitSemaphoreCount;i++){
        auto s=(SemaphoreState*)b.pWaitSemaphores[i];
        if(!s->timeline)s->consume();
    }
    return VK_SUCCESS;
}
