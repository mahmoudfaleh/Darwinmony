// A freestanding guest built with a Linux ARM64 compiler target.

#include <vulkan/vulkan.h>
#include "check.h"
typedef unsigned long word;
static long call(word nr, word a,word b,word c){
    register word x8 asm("x8")=nr,x0 asm("x0")=a,x1 asm("x1")=b,x2 asm("x2")=c;
    asm volatile("svc #0":"+r"(x0):"r"(x8),"r"(x1),"r"(x2):"memory","cc");
    return x0;
}
static void say(const char *s){
    word n=0;
    while(s[n])n++;
    call(64,1,(word)s,n);
}
void *memset(void *dst,int v,word n){
    unsigned char *p=dst;
    while(n--)*p++=v;
    return dst;
}
static int gpu(PFN_vkGetInstanceProcAddr g);
int test(word *sp){
    if(sp[0]!=2 || *(char*)sp[2]!='d')return 1;
    word *a=sp+sp[0]+3;

    int headers=0;
    for(;*a;a+=2){
        if(a[0]==3 && a[1])headers++;
        if(a[0]==6 && a[1]==16384)headers++;

    }
    long t[2];
    if(headers!=2 || call(172,0,0,0)<=0 || call(113,1,(word)t,0) ||
       call(9999,0,0,0)!=-38 || call(278,(word)t,16,0)!=16)return 2;
    say("ARM64 ELF stack, syscalls and return path passed\n");
#ifdef CPU_ONLY
    return 0;
#else
    return gpu(vkGetInstanceProcAddr);
#endif
}
#define CHECK(x) do { if((x)!=VK_SUCCESS){say(#x " failed\n");return 3;} } while(0)
#define INSTANCE(f) ((PFN_##f)g(instance,#f))
#define DEVICE(f) ((PFN_##f)resolve(device,#f))
static int gpu(PFN_vkGetInstanceProcAddr g){
    VkInstance instance=0;
    VkInstanceCreateInfo create={.sType=VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    CHECK(vkCreateInstance(&create,0,&instance));
    uint32_t count=1;
    VkPhysicalDevice physical;
    VkResult result=INSTANCE(vkEnumeratePhysicalDevices)(instance,&count,&physical);
    if((result!=VK_SUCCESS && result!=VK_INCOMPLETE)||count!=1)return 4;
    VkPhysicalDeviceProperties props;
    INSTANCE(vkGetPhysicalDeviceProperties)(physical,&props);
    say("Guest Vulkan device: ");say(props.deviceName);say("\n");
    if(props.deviceType==VK_PHYSICAL_DEVICE_TYPE_CPU)return 5;
    float priority=1;
    VkDeviceQueueCreateInfo queueInfo={.sType=VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueCount=1,.pQueuePriorities=&priority};
    VkDeviceCreateInfo deviceInfo={.sType=VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .queueCreateInfoCount=1,.pQueueCreateInfos=&queueInfo};
    VkDevice device;
    CHECK(INSTANCE(vkCreateDevice)(physical,&deviceInfo,0,&device));
    PFN_vkGetDeviceProcAddr resolve=INSTANCE(vkGetDeviceProcAddr);
    VkQueue queue;
    DEVICE(vkGetDeviceQueue)(device,0,0,&queue);
    VkCommandPoolCreateInfo poolInfo={.sType=VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    VkCommandPool pool;
    CHECK(DEVICE(vkCreateCommandPool)(device,&poolInfo,0,&pool));
    VkCommandBufferAllocateInfo cbInfo={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
        .commandPool=pool,.commandBufferCount=1};
    VkCommandBuffer cb;
    CHECK(DEVICE(vkAllocateCommandBuffers)(device,&cbInfo,&cb));
    const word size=1920*1080*4;
    VkBufferCreateInfo bi={.sType=VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size=size,.usage=VK_BUFFER_USAGE_TRANSFER_DST_BIT|VK_BUFFER_USAGE_STORAGE_BUFFER_BIT};
    VkBuffer buffer;
    CHECK(DEVICE(vkCreateBuffer)(device,&bi,0,&buffer));
    VkMemoryRequirements req;
    DEVICE(vkGetBufferMemoryRequirements)(device,buffer,&req);
    VkPhysicalDeviceMemoryProperties mem;
    INSTANCE(vkGetPhysicalDeviceMemoryProperties)(physical,&mem);
    uint32_t index=0,required=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    for(;index<mem.memoryTypeCount;index++)
        if((req.memoryTypeBits&(1u<<index)) && (mem.memoryTypes[index].propertyFlags&required)==required)break;
    if(index==mem.memoryTypeCount)return 6;
    VkMemoryAllocateInfo ai={.sType=VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .allocationSize=req.size,.memoryTypeIndex=index};
    VkDeviceMemory memory;
    CHECK(DEVICE(vkAllocateMemory)(device,&ai,0,&memory));
    CHECK(DEVICE(vkBindBufferMemory)(device,buffer,memory,0));
    VkShaderModuleCreateInfo shaderInfo={.sType=VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
        .codeSize=sizeof(check_spv),.pCode=check_spv};
    VkShaderModule shader;
    CHECK(DEVICE(vkCreateShaderModule)(device,&shaderInfo,0,&shader));
    VkDescriptorSetLayoutBinding binding={.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
        .descriptorCount=1,.stageFlags=VK_SHADER_STAGE_COMPUTE_BIT};
    VkDescriptorSetLayoutCreateInfo setInfo={.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount=1,.pBindings=&binding};
    VkDescriptorSetLayout setLayout;
    CHECK(DEVICE(vkCreateDescriptorSetLayout)(device,&setInfo,0,&setLayout));
    VkPipelineLayoutCreateInfo layoutInfo={.sType=VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount=1,.pSetLayouts=&setLayout};
    VkPipelineLayout layout;
    CHECK(DEVICE(vkCreatePipelineLayout)(device,&layoutInfo,0,&layout));
    VkComputePipelineCreateInfo pci={.sType=VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
        .layout=layout,.stage={.sType=VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
        .stage=VK_SHADER_STAGE_COMPUTE_BIT,.module=shader,.pName="main"}};
    VkPipeline pipeline;
    CHECK(DEVICE(vkCreateComputePipelines)(device,0,1,&pci,0,&pipeline));
    VkDescriptorPoolSize poolSize={VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1};
    VkDescriptorPoolCreateInfo dpInfo={.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
        .maxSets=1,.poolSizeCount=1,.pPoolSizes=&poolSize};
    VkDescriptorPool dp;
    CHECK(DEVICE(vkCreateDescriptorPool)(device,&dpInfo,0,&dp));
    VkDescriptorSetAllocateInfo dsInfo={.sType=VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
        .descriptorPool=dp,.descriptorSetCount=1,.pSetLayouts=&setLayout};
    VkDescriptorSet set;
    CHECK(DEVICE(vkAllocateDescriptorSets)(device,&dsInfo,&set));
    VkDescriptorBufferInfo db={buffer,0,size};
    VkWriteDescriptorSet update={.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
        .dstSet=set,.descriptorCount=1,.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,.pBufferInfo=&db};
    DEVICE(vkUpdateDescriptorSets)(device,1,&update,0,0);
    VkCommandBufferBeginInfo begin={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    CHECK(DEVICE(vkBeginCommandBuffer)(cb,&begin));
    DEVICE(vkCmdFillBuffer)(cb,buffer,0,size,0xff4599cc);
    VkMemoryBarrier barrier={.sType=VK_STRUCTURE_TYPE_MEMORY_BARRIER,
        .srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT,.dstAccessMask=VK_ACCESS_SHADER_READ_BIT|VK_ACCESS_SHADER_WRITE_BIT};
    DEVICE(vkCmdPipelineBarrier)(cb,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,0,1,&barrier,0,0,0,0);
    DEVICE(vkCmdBindPipeline)(cb,VK_PIPELINE_BIND_POINT_COMPUTE,pipeline);
    DEVICE(vkCmdBindDescriptorSets)(cb,VK_PIPELINE_BIND_POINT_COMPUTE,layout,0,1,&set,0,0);
    DEVICE(vkCmdDispatch)(cb,size/(4*64),1,1);
    barrier.srcAccessMask=VK_ACCESS_SHADER_WRITE_BIT;
    barrier.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
    DEVICE(vkCmdPipelineBarrier)(cb,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&barrier,0,0,0,0);
    CHECK(DEVICE(vkEndCommandBuffer)(cb));
    VkSubmitInfo submit={.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&cb};
    CHECK(DEVICE(vkQueueSubmit)(queue,1,&submit,0));
    CHECK(DEVICE(vkQueueWaitIdle)(queue));
    void *out;
    CHECK(DEVICE(vkMapMemory)(device,memory,0,size,0,&out));
    for(word i=0;i<size/4;i++)if(((uint32_t*)out)[i]!=(0xff4599ccu^i))return 7;
    DEVICE(vkUnmapMemory)(device,memory);
    DEVICE(vkDestroyDescriptorPool)(device,dp,0);
    DEVICE(vkDestroyPipeline)(device,pipeline,0);
    DEVICE(vkDestroyPipelineLayout)(device,layout,0);
    DEVICE(vkDestroyDescriptorSetLayout)(device,setLayout,0);
    DEVICE(vkDestroyShaderModule)(device,shader,0);
    DEVICE(vkDestroyBuffer)(device,buffer,0);
    DEVICE(vkFreeMemory)(device,memory,0);
    DEVICE(vkDestroyCommandPool)(device,pool,0);
    DEVICE(vkDestroyDevice)(device,0);
    INSTANCE(vkDestroyInstance)(instance,0);
    say("Guest vkCmdDispatch, vkQueueSubmit and 1920x1080 buffer readback passed\n");
    return 0;
}
