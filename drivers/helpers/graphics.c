// Runs as a regular guest process after the display socket is listening.
// Failures are diagnostic only. Never block init on an unsupported GPU call.
#include <stdio.h>
#include <dlfcn.h>
#include <string.h>
#include <vulkan/vulkan.h>
#include "malevk-frame.h"
// Exercise a renderer-sized guest allocation, independent of presentation.
static int check_heap(PFN_vkGetDeviceProcAddr proc,VkDevice d,const VkPhysicalDeviceMemoryProperties* mem){
    PFN_vkAllocateMemory allocate=(PFN_vkAllocateMemory)proc(d,"vkAllocateMemory");
    PFN_vkFreeMemory release=(PFN_vkFreeMemory)proc(d,"vkFreeMemory");
    PFN_vkMapMemory map=(PFN_vkMapMemory)proc(d,"vkMapMemory");
    PFN_vkUnmapMemory unmap=(PFN_vkUnmapMemory)proc(d,"vkUnmapMemory");
    if(!allocate||!release||!map||!unmap)return 16;
    unsigned flags=VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT|VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    for(unsigned i=0;i<mem->memoryTypeCount;i++){
        if((mem->memoryTypes[i].propertyFlags&flags)!=flags)continue;
        VkMemoryAllocateInfo info={.sType=VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,.allocationSize=8u<<20,.memoryTypeIndex=i};
        VkDeviceMemory m;
        if(allocate(d,&info,NULL,&m))return 17;
        void* data=NULL;
        int status=18;
        if(!map(d,m,0,VK_WHOLE_SIZE,0,&data)){
            volatile unsigned char* bytes=data;
            bytes[0]=17;bytes[info.allocationSize-1]=71;
            if(bytes[0]==17&&bytes[info.allocationSize-1]==71)status=0;
            unmap(d,m);
        }
        release(d,m,NULL);
        return status;
    }
    return 16;
}
// DDGR constructs a timeline with an initial value of zero before its
// first draw. Check that exact request, then exercise both signal paths.
static int check_timeline(PFN_vkGetDeviceProcAddr proc,VkDevice d,VkQueue q,PFN_vkQueueSubmit submit){
    PFN_vkCreateSemaphore create=(PFN_vkCreateSemaphore)proc(d,"vkCreateSemaphore");
    PFN_vkDestroySemaphore destroy=(PFN_vkDestroySemaphore)proc(d,"vkDestroySemaphore");
    PFN_vkGetSemaphoreCounterValue readValue=(PFN_vkGetSemaphoreCounterValue)proc(d,"vkGetSemaphoreCounterValue");
    PFN_vkSignalSemaphore signalValue=(PFN_vkSignalSemaphore)proc(d,"vkSignalSemaphore");
    PFN_vkWaitSemaphores waitValues=(PFN_vkWaitSemaphores)proc(d,"vkWaitSemaphores");
    if(!readValue)readValue=(PFN_vkGetSemaphoreCounterValue)proc(d,"vkGetSemaphoreCounterValueKHR");
    if(!signalValue)signalValue=(PFN_vkSignalSemaphore)proc(d,"vkSignalSemaphoreKHR");
    if(!waitValues)waitValues=(PFN_vkWaitSemaphores)proc(d,"vkWaitSemaphoresKHR");
    if(!create||!destroy)return 19;
    VkSemaphoreTypeCreateInfo type={.sType=VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO,.semaphoreType=VK_SEMAPHORE_TYPE_TIMELINE};
    VkSemaphoreCreateInfo info={.sType=VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO,.pNext=&type};
    VkSemaphore sem=VK_NULL_HANDLE;
    VkResult result=create(d,&info,NULL,&sem);
    fprintf(stderr,"DDGR timeline creation returned %d\n",result);
    if(result!=VK_SUCCESS)return 20;
    int stage=21;
    uint64_t value=1,one=1,two=2;
    VkSemaphoreSignalInfo signal={.sType=VK_STRUCTURE_TYPE_SEMAPHORE_SIGNAL_INFO,.semaphore=sem,.value=one};
    VkTimelineSemaphoreSubmitInfo points={.sType=VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO,
        .waitSemaphoreValueCount=1,.pWaitSemaphoreValues=&one,.signalSemaphoreValueCount=1,.pSignalSemaphoreValues=&two};
    VkPipelineStageFlags mask=VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    VkSubmitInfo batch={.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.pNext=&points,.waitSemaphoreCount=1,
        .pWaitSemaphores=&sem,.pWaitDstStageMask=&mask,.signalSemaphoreCount=1,.pSignalSemaphores=&sem};
    VkSemaphoreWaitInfo wait={.sType=VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO,.semaphoreCount=1,.pSemaphores=&sem,.pValues=&two};
    if(readValue&&signalValue&&waitValues&&!readValue(d,sem,&value)&&value==0&&
       waitValues(d,&wait,0)==VK_TIMEOUT&&!signalValue(d,&signal)&&!submit(q,1,&batch,VK_NULL_HANDLE)&&
       !waitValues(d,&wait,1000000000)&&!readValue(d,sem,&value)&&value==2)stage=0;
    destroy(d,sem,NULL);
    fprintf(stderr,"DDGR timeline 0 -> 1 -> 2: %s (%d)\n",stage?"failed":"passed",stage);
    return stage;
}
// Pura 70 Pro+ 7.0.0.130 SP6, RsVulkanInterface base extension list.
// The helper must exercise the renderer's request, including promotions.
static int check_device(PFN_vkGetInstanceProcAddr get,VkInstance instance,VkPhysicalDevice gpu){
    PFN_vkCreateDevice create=(PFN_vkCreateDevice)get(instance,"vkCreateDevice");
    PFN_vkGetDeviceProcAddr deviceProc=(PFN_vkGetDeviceProcAddr)get(instance,"vkGetDeviceProcAddr");
    if(!create||!deviceProc)return 8;
    const char* names[]={"VK_KHR_external_semaphore_fd","VK_KHR_sampler_ycbcr_conversion",
        "VK_KHR_maintenance1","VK_KHR_maintenance2","VK_KHR_maintenance3",
        "VK_KHR_get_memory_requirements2","VK_KHR_bind_memory2",
        "VK_OHOS_native_buffer","VK_OHOS_external_memory","VK_KHR_timeline_semaphore"};
    fprintf(stderr,"Renderer profile: Pura 70 SP6, 9 base extensions + timeline\n");
    float priority=1;
    VkDeviceQueueCreateInfo queue={VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,NULL,0,0,1,&priority};
    VkDeviceCreateInfo info={.sType=VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,.queueCreateInfoCount=1,
        .pQueueCreateInfos=&queue,.enabledExtensionCount=sizeof(names)/sizeof(names[0]),.ppEnabledExtensionNames=names};
    // The renderer queries this chain and passes it straight to vkCreateDevice.
    PFN_vkGetPhysicalDeviceFeatures2 query=(PFN_vkGetPhysicalDeviceFeatures2)get(instance,"vkGetPhysicalDeviceFeatures2");
    if(!query)return 12;
    VkPhysicalDeviceSamplerYcbcrConversionFeatures yuv={.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SAMPLER_YCBCR_CONVERSION_FEATURES};
    struct {VkStructureType sType;void* pNext;uint32_t hint;} vendor={(VkStructureType)0x7fffffda,&yuv,0x100000};
    VkPhysicalDeviceSynchronization2Features sync={.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES,.pNext=&vendor};
    VkPhysicalDeviceDescriptorIndexingFeatures indexing={.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES,.pNext=&sync};
    VkPhysicalDeviceTimelineSemaphoreFeatures timeline={.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES,.pNext=&indexing};
    VkPhysicalDeviceFeatures2 features={.sType=VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,.pNext=&timeline};
    query(gpu,&features);
    if(!timeline.timelineSemaphore)return 19;
    info.pNext=&features;
    VkDevice d=NULL;
    VkResult r=create(gpu,&info,NULL,&d);
    fprintf(stderr,"OHOS Vulkan device creation returned %d\n",r);
    if(r!=VK_SUCCESS||!d)return 9;
    PFN_vkDestroyDevice destroy=(PFN_vkDestroyDevice)deviceProc(d,"vkDestroyDevice");
    PFN_vkGetDeviceQueue getQueue=(PFN_vkGetDeviceQueue)deviceProc(d,"vkGetDeviceQueue");
    PFN_vkQueueSubmit submit=(PFN_vkQueueSubmit)deviceProc(d,"vkQueueSubmit");
    PFN_vkQueueWaitIdle wait=(PFN_vkQueueWaitIdle)deviceProc(d,"vkQueueWaitIdle");
    int stage=10;
    if(destroy&&getQueue&&submit&&wait){
        VkQueue q=NULL;
        PFN_vkGetDeviceQueue2 queue2=(PFN_vkGetDeviceQueue2)deviceProc(d,"vkGetDeviceQueue2");
        VkDeviceQueueInfo2 qi={.sType=VK_STRUCTURE_TYPE_DEVICE_QUEUE_INFO_2};
        if(queue2)queue2(d,&qi,&q);
        else getQueue(d,0,0,&q);
        int native=deviceProc(d,"vkGetNativeBufferPropertiesOHOS")!=NULL;
        fprintf(stderr,"Renderer lookups: native buffer properties %s, queue2 %s\n",
            native?"found":"missing",queue2?"found":"missing");
        VkSubmitInfo batch={.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO};
        if(q&&submit(q,1,&batch,VK_NULL_HANDLE)==VK_SUCCESS&&wait(q)==VK_SUCCESS)stage=0;
        else stage=11;
        const char* required[]={"vkAllocateMemory","vkBindImageMemory","vkBindImageMemory2","vkCreateImage",
            "vkCreateSemaphore","vkDestroyImage","vkDestroySemaphore","vkDeviceWaitIdle","vkFreeMemory",
            "vkGetImageMemoryRequirements","vkQueueSubmit","vkGetNativeBufferPropertiesOHOS",
            "vkQueueSignalReleaseImageOHOS","vkImportSemaphoreFdKHR","vkGetSemaphoreFdKHR","vkCmdCopyImage",
            "vkCmdBlitImage","vkCmdUpdateBuffer","vkCmdClearAttachments"};
        unsigned count=sizeof(required)/sizeof(required[0]),found=0;
        for(unsigned i=0;i<count;i++){
            if(deviceProc(d,required[i]))found++;
            else fprintf(stderr,"Missing renderer function %s\n",required[i]);
        }
        fprintf(stderr,"Renderer device functions %u/%u\n",found,count);
        if(!native)stage=13;
        else if(found!=count)stage=14;
        else if(!queue2)stage=15;
        if(!stage)stage=check_timeline(deviceProc,d,q,submit);
#ifndef TEST_GLES
        if(!stage){
            stage=check_frame(deviceProc,d,q);
            fprintf(stderr,"DDGR damage pass and Vulkan pixel readback: %s (%d)\n",stage?"failed":"passed",stage);
        }
#endif
    }
    if(!stage){
        PFN_vkGetPhysicalDeviceMemoryProperties memory=(PFN_vkGetPhysicalDeviceMemoryProperties)get(instance,"vkGetPhysicalDeviceMemoryProperties");
        VkPhysicalDeviceMemoryProperties props={0};
        if(memory)memory(gpu,&props);
        stage=check_heap(deviceProc,d,&props);
        fprintf(stderr,"Device-local 8 MiB allocation and mapping: %s (%d)\n",stage?"failed":"passed",stage);
    }
    if(destroy)destroy(d,NULL);
    return stage;
}
static int discover(void){
    void* lib=dlopen("libvulkan.so",RTLD_LOCAL|RTLD_NOW);
    if(!lib)lib=dlopen("/system/lib64/ndk/libvulkan.so",RTLD_LOCAL|RTLD_NOW);
    if(!lib){fprintf(stderr,"Vulkan loader unavailable: %s\n",dlerror());return 1;}
    PFN_vkGetInstanceProcAddr get=(PFN_vkGetInstanceProcAddr)dlsym(lib,"vkGetInstanceProcAddr");
    if(!get)return 2;
    PFN_vkCreateInstance make=(PFN_vkCreateInstance)get(NULL,"vkCreateInstance");
    if(!make)return 3;
    const char* ext[]={"VK_KHR_get_physical_device_properties2"};
    VkApplicationInfo app={.sType=VK_STRUCTURE_TYPE_APPLICATION_INFO,.apiVersion=VK_API_VERSION_1_2};
    VkInstanceCreateInfo ci={.sType=VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,.pApplicationInfo=&app,.enabledExtensionCount=1,.ppEnabledExtensionNames=ext};
    VkInstance i=NULL;
    VkResult r=make(&ci,NULL,&i);
    if(r){fprintf(stderr,"vkCreateInstance returned %d\n",r);return 4;}
    PFN_vkEnumeratePhysicalDevices devices=(PFN_vkEnumeratePhysicalDevices)get(i,"vkEnumeratePhysicalDevices");
    PFN_vkGetPhysicalDeviceProperties props=(PFN_vkGetPhysicalDeviceProperties)get(i,"vkGetPhysicalDeviceProperties");
    PFN_vkDestroyInstance destroy=(PFN_vkDestroyInstance)get(i,"vkDestroyInstance");
    if(!devices||!props||!destroy)return 5;
    VkPhysicalDevice gpu;
    uint32_t count=1;
    int status=6;
    if(devices(i,&count,&gpu)>=0&&count){
        VkPhysicalDeviceProperties p={0};props(gpu,&p);
        fprintf(stderr,"Vulkan guest device: %.255s\n",p.deviceName);
        status=strcmp(p.deviceName,"Malemony display bridge")?7:check_device(get,i,gpu);
    }
    destroy(i,NULL);
    return status;
}
int check_gles(const char* path){
    void* lib=dlopen(path,RTLD_LOCAL|RTLD_NOW);
    if(!lib){fprintf(stderr,"GLES bridge unavailable: %s\n",dlerror());return 1;}
#define F(T,N,...) T (*N)(__VA_ARGS__)=dlsym(lib,#N); if(!N){fprintf(stderr,"Missing " #N "\n");return 2;}
    typedef unsigned U;
    F(int,maleglesOpen,U,U)
    F(void,maleglesClose,void)
    F(U,glCreateShader,U)
    F(void,glShaderSource,U,int,const char*const*,const int*)
    F(void,glCompileShader,U)
    F(void,glGetShaderiv,U,U,int*)
    F(U,glCreateProgram,void)
    F(void,glAttachShader,U,U)
    F(void,glBindAttribLocation,U,U,const char*)
    F(void,glLinkProgram,U)
    F(void,glGetProgramiv,U,U,int*)
    F(void,glUseProgram,U)
    F(void,glVertexAttribPointer,U,int,U,unsigned char,int,const void*)
    F(void,glEnableVertexAttribArray,U)
    F(void,glClearColor,float,float,float,float)
    F(void,glClear,U)
    F(void,glDrawArrays,U,int,int)
    F(void,glReadPixels,int,int,int,int,U,U,void*)
    F(U,glGetError,void)
    if(!maleglesOpen(32,32))return 3;
    int result=4,ok=0;
    U program=glCreateProgram();
    const char* src[]={"attribute vec2 pos;void main(){gl_Position=vec4(pos,0.,1.);}",
                       "precision mediump float;void main(){gl_FragColor=vec4(0.,1.,0.,1.);}"};
    for(int i=0;i<2;i++){
        U s=glCreateShader(i?0x8b30:0x8b31);
        glShaderSource(s,1,&src[i],NULL);glCompileShader(s);
        glGetShaderiv(s,0x8b81,&ok);if(!ok)goto end;
        glAttachShader(program,s);
    }
    glBindAttribLocation(program,0,"pos");glLinkProgram(program);
    glGetProgramiv(program,0x8b82,&ok);
    if(!ok){result=5;goto end;}
    glUseProgram(program);
    float points[]={-1,-1,1,-1,-1,1};
    glVertexAttribPointer(0,2,0x1406,0,0,points);glEnableVertexAttribArray(0);
    glClearColor(1,0,0,1);glClear(0x4000);glDrawArrays(4,0,3);
    unsigned char pixels[32*32*4]={0};
    glReadPixels(0,0,32,32,0x1908,0x1401,pixels);
    result=glGetError()||memcmp(pixels+4*132,"\0\xff\0\xff",4)||
           memcmp(pixels+4*924,"\xff\0\0\xff",4)?6:0;
end:
    maleglesClose();
    return result;
}
#ifndef TEST_GLES
int main(void){
    fprintf(stderr,"Malemony guest runtime started\n");
    int g=check_gles("/vendor/lib64/passthrough/libmalegles.so");
    fprintf(stderr,"GLES shader draw and readback: %s (%d)\n",g?"failed":"passed",g);
    int v=discover();
    fprintf(stderr,"Firmware Vulkan device and queue: %s (%d)\n",v?"failed":"passed",v);
    return v||g;
}
#endif
