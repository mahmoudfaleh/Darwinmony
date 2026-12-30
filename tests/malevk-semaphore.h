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

static void testTimeline(VkDevice d,VkQueue q){
    using namespace wsi;
    auto read=(PFN_vkGetSemaphoreCounterValueKHR)guestGetDeviceProcAddr(d,"vkGetSemaphoreCounterValueKHR");
    auto hostSignal=(PFN_vkSignalSemaphoreKHR)guestGetDeviceProcAddr(d,"vkSignalSemaphoreKHR");
    auto hostWait=(PFN_vkWaitSemaphoresKHR)guestGetDeviceProcAddr(d,"vkWaitSemaphoresKHR");
    assert(read&&hostSignal&&hostWait);
    const uint64_t base=1ull<<36;
    VkSemaphoreTypeCreateInfo type{VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO,nullptr,VK_SEMAPHORE_TYPE_TIMELINE,base};
    VkSemaphoreCreateInfo ci{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO,&type};
    VkSemaphore sem[3];
    assert(!semaphore(d,&ci,nullptr,&sem[0])&&!semaphore(d,&ci,nullptr,&sem[1]));
    ci.pNext=nullptr;
    assert(!semaphore(d,&ci,nullptr,&sem[2]));
    uint64_t targets[]={base,base+1};
    VkSemaphoreWaitInfo wait{VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO,nullptr,VK_SEMAPHORE_WAIT_ANY_BIT,2,sem,targets};
    assert(hostWait(d,&wait,0)==VK_SUCCESS);
    wait.flags=0;
    assert(hostWait(d,&wait,100000)==VK_TIMEOUT);
    VkSemaphoreSignalInfo next{VK_STRUCTURE_TYPE_SEMAPHORE_SIGNAL_INFO,nullptr,sem[1],base+1};
    std::thread producer([&]{usleep(1000);assert(!hostSignal(d,&next));});
    assert(!hostWait(d,&wait,1000000000));
    producer.join();
    assert(hostSignal(d,&next)!=VK_SUCCESS);
    VkSemaphore mixed[]={sem[2],sem[1]};
    uint64_t waits[]={0,base+1},signals[]={0,base+3};
    signal(sem[2],VK_NULL_HANDLE);
    VkTimelineSemaphoreSubmitInfo values{VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO,nullptr,2,waits,1,signals};
    VkSubmitInfo batch{VK_STRUCTURE_TYPE_SUBMIT_INFO,&values};
    batch.waitSemaphoreCount=batch.signalSemaphoreCount=2;
    batch.pWaitSemaphores=batch.pSignalSemaphores=mixed;
    // Invalid counts must fail before consuming the binary wait.
    assert(submit(q,1,&batch,VK_NULL_HANDLE)!=VK_SUCCESS);
    values.signalSemaphoreValueCount=2;
    assert(!submit(q,1,&batch,VK_NULL_HANDLE));
    assert(consume(1,mixed)&&!consume(1,mixed));
    uint64_t result=0;
    assert(!read(d,sem[1],&result)&&result==base+3);
    assert(!hostWait(d,&wait,0)&&!hostWait(d,&wait,0));
    VkImportSemaphoreFdInfoKHR fd{VK_STRUCTURE_TYPE_IMPORT_SEMAPHORE_FD_INFO_KHR,nullptr,sem[1],
        VK_SEMAPHORE_IMPORT_TEMPORARY_BIT,syncFd,-1};
    assert(importSemaphore(d,&fd)==VK_ERROR_INVALID_EXTERNAL_HANDLE);
    for(auto s:sem)destroySemaphore(d,s,nullptr);
    puts("64-bit timelines, wait-any/all, threaded signal and mixed batch passed");
}
