// Binary semaphore payloads for the synchronous bridge. A temporary import
// shadows the permanent payload until the first wait or SYNC_FD export.
static constexpr auto syncFd=VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_SYNC_FD_BIT;
struct Binary {
    Sync permanent;
    bool exportable=false,temporary=false;
    int fd=-1;
    void discard(){
        if(fd>=0)close(fd);
        fd=-1;temporary=false;
    }
    ~Binary(){discard();}
    bool available(){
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
    for(auto p=(const VkBaseInStructure*)ci->pNext;p;p=p->pNext){
        if(p->sType==VK_STRUCTURE_TYPE_EXPORT_SEMAPHORE_CREATE_INFO){
            auto mask=((const VkExportSemaphoreCreateInfo*)p)->handleTypes;
            if(mask&~syncFd)return VK_ERROR_FEATURE_NOT_PRESENT;
            exportable=mask!=0;
        }else if(p->sType!=VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO||
                ((const VkSemaphoreTypeCreateInfo*)p)->semaphoreType!=VK_SEMAPHORE_TYPE_BINARY)
            return VK_ERROR_FEATURE_NOT_PRESENT;
    }
    auto s=new Binary{};
    if(!s)return VK_ERROR_OUT_OF_HOST_MEMORY;
    s->exportable=exportable;
    *out=VkSemaphore(s);return VK_SUCCESS;
}
static void destroySemaphore(VkDevice,VkSemaphore s,const VkAllocationCallbacks*){delete (Binary*)s;}
static VkResult importSemaphore(VkDevice,const VkImportSemaphoreFdInfoKHR* info){
    if(!info||!info->semaphore||info->handleType!=syncFd||info->flags!=VK_SEMAPHORE_IMPORT_TEMPORARY_BIT||
       info->pNext||info->fd< -1||(info->fd>=0&&fcntl(info->fd,F_GETFD)<0))return VK_ERROR_INVALID_EXTERNAL_HANDLE;
    auto s=(Binary*)info->semaphore;
    s->discard();s->temporary=true;s->fd=info->fd;
    return VK_SUCCESS;
}
static VkResult exportSemaphore(VkDevice,const VkSemaphoreGetFdInfoKHR* info,int* out){
    if(!info||!out||!info->semaphore||info->pNext||info->handleType!=syncFd)return VK_ERROR_INVALID_EXTERNAL_HANDLE;
    auto s=(Binary*)info->semaphore;
    if(!s->exportable||(!s->temporary&&!s->permanent.get()))return VK_ERROR_INVALID_EXTERNAL_HANDLE;
    // -1 is Vulkan's already-signaled sync file. An imported fd instead
    // transfers directly to the caller, preserving any outstanding wait.
    *out=s->fd;s->fd=-1;s->consume();
    return VK_SUCCESS;
}
static bool consume(u32 n,const VkSemaphore* sem){
    for(u32 j=0;j<n;j++)if(!((Binary*)sem[j])->available())return false;
    for(u32 j=0;j<n;j++)((Binary*)sem[j])->consume();
    return true;
}
static void signal(VkSemaphore sem,VkFence f){
    if(sem)((Binary*)sem)->permanent.set(true);
    if(f)((Sync*)f)->set(true);
}
