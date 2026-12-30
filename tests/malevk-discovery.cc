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
    const char* extensions[]={"VK_OHOS_native_buffer","VK_OHOS_external_memory"};
    for(int j=0;j<3;j++){
        dc.enabledExtensionCount=j?2:0;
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
        assert(req.size==4096 && !vkBindImageMemory(d,image,mem,0));
        vkDestroyImage(d,image,nullptr);
        vkFreeMemory(d,mem,nullptr);
        vkDestroyDevice(d,nullptr);
    }
    vkDestroyInstance(instance,nullptr);
    puts("System loader: enumeration, queue, memory and device recreation passed without a display");
}
