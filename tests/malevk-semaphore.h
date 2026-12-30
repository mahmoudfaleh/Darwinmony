// Pipe readiness models the waitable fd. The bridge never creates a fake
// sync file for completed work; Vulkan represents that case with -1.
static void testSemaphore(VkDevice device){
    using namespace wsi;
    VkExportSemaphoreCreateInfo ex{VK_STRUCTURE_TYPE_EXPORT_SEMAPHORE_CREATE_INFO,nullptr,syncFd};
    VkSemaphoreCreateInfo ci{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO,&ex};
    VkSemaphore s;
    assert(!semaphore(device,&ci,nullptr,&s));
    VkImportSemaphoreFdInfoKHR in{VK_STRUCTURE_TYPE_IMPORT_SEMAPHORE_FD_INFO_KHR,nullptr,s,
        VK_SEMAPHORE_IMPORT_TEMPORARY_BIT,syncFd,-1};
    VkSemaphoreGetFdInfoKHR get{VK_STRUCTURE_TYPE_SEMAPHORE_GET_FD_INFO_KHR,nullptr,s,syncFd};
    int out=99;
    assert(!importSemaphore(device,&in)&&consume(1,&s)&&!consume(1,&s));
    signal(s,VK_NULL_HANDLE);
    assert(!exportSemaphore(device,&get,&out)&&out==-1&&!consume(1,&s));
    int fds[2];
    assert(!pipe(fds));
    in.fd=fds[0];in.flags=0;
    assert(importSemaphore(device,&in)==VK_ERROR_INVALID_EXTERNAL_HANDLE&&fcntl(in.fd,F_GETFD)>=0);
    in.flags=VK_SEMAPHORE_IMPORT_TEMPORARY_BIT;
    signal(s,VK_NULL_HANDLE);
    assert(!importSemaphore(device,&in));
    assert(write(fds[1],"x",1)==1&&consume(1,&s));
    assert(fcntl(in.fd,F_GETFD)==-1&&consume(1,&s)&&!consume(1,&s));
    close(fds[1]);
    assert(!pipe(fds));
    in.fd=fds[0];
    assert(!importSemaphore(device,&in)&&!exportSemaphore(device,&get,&out));
    assert(out>=0&&fcntl(out,F_GETFD)>=0&&!consume(1,&s));
    close(out);close(fds[1]);
    assert(!pipe(fds));in.fd=fds[0];
    assert(!importSemaphore(device,&in));
    destroySemaphore(device,s,nullptr);
    assert(fcntl(in.fd,F_GETFD)==-1);
    close(fds[1]);
    puts("Temporary semaphore import, wait, re-export and FD lifetime passed");
}
