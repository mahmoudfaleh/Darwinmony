// Exercise the system Vulkan loader with only the opt-in Malemony manifest.
#include <vulkan/vulkan.h>
#include <cassert>
#include <cstdio>
#include <cstring>
#include "malevk-transfer.h"
int main(){
    VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    VkInstance instance{};
    assert(vkCreateInstance(&ci,nullptr,&instance)==VK_SUCCESS);
    uint32_t count=0;
    assert(!vkEnumeratePhysicalDevices(instance,&count,nullptr)&&count==1);
    VkPhysicalDevice gpu;
    assert(!vkEnumeratePhysicalDevices(instance,&count,&gpu));
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(gpu,&props);
    assert(!strcmp(props.deviceName,"Malemony display bridge"));
    assert(!vkGetInstanceProcAddr(instance,"malevkAttach"));
    float priority=1;
    VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,nullptr,0,0,1,&priority};
    VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dc.queueCreateInfoCount=1;dc.pQueueCreateInfos=&q;
    const char* extensions[]={"VK_OHOS_native_buffer","VK_OHOS_external_memory","VK_KHR_get_memory_requirements2",
        "VK_KHR_bind_memory2","VK_KHR_dedicated_allocation"};
    for(int j=0;j<3;j++){
        dc.enabledExtensionCount=j==2?5:j?2:0;
        dc.ppEnabledExtensionNames=extensions;
        VkDevice d{};
        auto r=vkCreateDevice(gpu,&dc,nullptr,&d);
        if(r){fprintf(stderr,"device error %d\n",r);return 1;}
        VkQueue queue{};
        vkGetDeviceQueue(d,0,0,&queue);
        assert(queue && !vkQueueWaitIdle(queue));
        if(j==1)transfers(d,queue);
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,nullptr,4096,0};
        VkDeviceMemory mem{};
        assert(!vkAllocateMemory(d,&ai,nullptr,&mem));
        void* ptr;
        assert(!vkMapMemory(d,mem,0,VK_WHOLE_SIZE,0,&ptr));
        memset(ptr,42,4096);
        vkUnmapMemory(d,mem);
        VkImageCreateInfo im{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        im.imageType=VK_IMAGE_TYPE_2D; im.extent={32,32,1}; im.format=VK_FORMAT_R8G8B8A8_UNORM;
        im.samples=VK_SAMPLE_COUNT_1_BIT;im.arrayLayers=im.mipLevels=1;
        im.tiling=VK_IMAGE_TILING_LINEAR;im.initialLayout=VK_IMAGE_LAYOUT_PREINITIALIZED;
        im.usage=VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        VkImage image{};
        assert(!vkCreateImage(d,&im,nullptr,&image));
        VkMemoryRequirements req{};
        vkGetImageMemoryRequirements(d,image,&req);
        assert(req.size==4096);
        if(j!=2)assert(!vkBindImageMemory(d,image,mem,0));
        else {
#define GET(name) auto name=(PFN_##name)vkGetDeviceProcAddr(d,#name);assert(name)
            GET(vkGetImageMemoryRequirements2KHR);
            GET(vkGetBufferMemoryRequirements2KHR);
            GET(vkGetImageSparseMemoryRequirements2KHR);
            GET(vkBindImageMemory2KHR);
            GET(vkBindBufferMemory2KHR);
#undef GET
            VkMemoryDedicatedRequirements flags{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS,nullptr,1,1};
            VkMemoryRequirements2 out{VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2,&flags};
            VkImageMemoryRequirementsInfo2 ii{VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2,nullptr,image};
            vkGetImageMemoryRequirements2KHR(d,&ii,&out);
            assert(!flags.requiresDedicatedAllocation&&!flags.prefersDedicatedAllocation&&out.memoryRequirements.size==4096);
            VkBindImageMemoryInfo bi{VK_STRUCTURE_TYPE_BIND_IMAGE_MEMORY_INFO,nullptr,image,mem,0};
            assert(!vkBindImageMemory2KHR(d,1,&bi));
            VkBufferCreateInfo bc{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
            bc.size=64;bc.usage=VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
            VkBuffer buffers[2];
            VkBindBufferMemoryInfo pairs[2]{};
            for(int k=0;k<2;k++){
                assert(!vkCreateBuffer(d,&bc,nullptr,buffers+k));
                VkBufferMemoryRequirementsInfo2 in{VK_STRUCTURE_TYPE_BUFFER_MEMORY_REQUIREMENTS_INFO_2,nullptr,buffers[k]};
                vkGetBufferMemoryRequirements2KHR(d,&in,&out);
                assert(out.memoryRequirements.size==64&&!flags.requiresDedicatedAllocation);
                VkMemoryDedicatedAllocateInfo only{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO,nullptr,VK_NULL_HANDLE,buffers[k]};
                VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,&only,64,0};
                pairs[k].sType=VK_STRUCTURE_TYPE_BIND_BUFFER_MEMORY_INFO;
                pairs[k].buffer=buffers[k];
                assert(!vkAllocateMemory(d,&alloc,nullptr,&pairs[k].memory));
            }
            assert(!vkBindBufferMemory2KHR(d,2,pairs));
            for(auto& pair:pairs){
                vkDestroyBuffer(d,pair.buffer,nullptr);
                vkFreeMemory(d,pair.memory,nullptr);
            }
            puts("KHR memory requirements, dedicated allocations and batched binds passed");
        }
        vkDestroyImage(d,image,nullptr);
        vkFreeMemory(d,mem,nullptr);
        vkDestroyDevice(d,nullptr);
    }
    vkDestroyInstance(instance,nullptr);
    puts("System loader: enumeration, queue, memory and device recreation passed without a display");
}
