// Opt-in virtual ICD. Instance and device lifetimes are independent of display buffers.
#include <vulkan/vk_icd.h>
namespace discovery {
struct Physical { VK_LOADER_DATA dispatch; };
struct Instance { VK_LOADER_DATA dispatch; Physical target; };
static VkResult VKAPI_CALL create(const VkInstanceCreateInfo* ci,const VkAllocationCallbacks* cb,VkInstance* out){
    if(!ci||!out||cb||ci->sType!=VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO)return VK_ERROR_INITIALIZATION_FAILED;
    if(ci->enabledExtensionCount)return VK_ERROR_EXTENSION_NOT_PRESENT;
    if(ci->enabledLayerCount)return VK_ERROR_LAYER_NOT_PRESENT;
    auto i=(Instance*)calloc(1,sizeof(Instance));
    if(!i)return VK_ERROR_OUT_OF_HOST_MEMORY;
    set_loader_magic_value(i);
    set_loader_magic_value(&i->target);
    *out=VkInstance(i);
    return VK_SUCCESS;
}
static void VKAPI_CALL destroy(VkInstance instance,const VkAllocationCallbacks*){
    free(instance);
}
static VkResult VKAPI_CALL devices(VkInstance instance,u32* n,VkPhysicalDevice* out){
    auto& target=((Instance*)instance)->target;

    if(out && !*n)return VK_INCOMPLETE;
    if(out)*out=VkPhysicalDevice(&target);
    *n=1;
    return VK_SUCCESS;
}
static VkResult VKAPI_CALL extensions(const char* layer,u32* n,VkExtensionProperties*){
    if(layer)return VK_ERROR_LAYER_NOT_PRESENT;
    *n=0;
    return VK_SUCCESS;
}
static VkResult VKAPI_CALL deviceExtensions(VkPhysicalDevice,const char* layer,u32* n,VkExtensionProperties* out){
    return extensions(layer,n,out);
}
static void VKAPI_CALL properties(VkPhysicalDevice handle,VkPhysicalDeviceProperties* out){
    *out={};out->apiVersion=VK_API_VERSION_1_0;
    out->deviceType=VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU;
    strcpy(out->deviceName,"Malemony display bridge");
    (void)handle;
    out->limits.maxImageDimension2D=malevk::MaxEdge;
    out->limits.maxFramebufferWidth=16384;out->limits.maxFramebufferHeight=16384;
    out->limits.maxMemoryAllocationCount=16;
    out->limits.maxPushConstantsSize=sizeof(malevk::PushData);
    out->limits.maxPerStageDescriptorSamplers=2;
    out->limits.maxBoundDescriptorSets=4;
}
static void VKAPI_CALL queues(VkPhysicalDevice,u32* n,VkQueueFamilyProperties* out){
    if(out && !*n)return;
    if(out)*out={VK_QUEUE_GRAPHICS_BIT,1,0,{1,1,1}};
    *n=1;
}
static void VKAPI_CALL memory(VkPhysicalDevice,VkPhysicalDeviceMemoryProperties* p){
    *p={};p->memoryTypeCount=p->memoryHeapCount=1;
    p->memoryTypes[0]={VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,0};
    p->memoryHeaps[0]={4*1024*1024,0};
}
static void VKAPI_CALL features(VkPhysicalDevice,VkPhysicalDeviceFeatures* p){*p={};}
static void VKAPI_CALL formats(VkPhysicalDevice,VkFormat format,VkFormatProperties* p){
    *p={};if(format==VK_FORMAT_R8G8B8A8_UNORM)p->linearTilingFeatures=VK_FORMAT_FEATURE_TRANSFER_SRC_BIT;
}
static VkResult VKAPI_CALL image(VkPhysicalDevice,VkFormat f,VkImageType t,VkImageTiling tiling,
        VkImageUsageFlags usage,VkImageCreateFlags flags,VkImageFormatProperties* p){
    if(f!=VK_FORMAT_R8G8B8A8_UNORM||t!=VK_IMAGE_TYPE_2D||tiling!=VK_IMAGE_TILING_LINEAR||
       usage!=VK_IMAGE_USAGE_TRANSFER_SRC_BIT||flags)return VK_ERROR_FORMAT_NOT_SUPPORTED;
    *p={{malevk::MaxEdge,malevk::MaxEdge,1},1,1,VK_SAMPLE_COUNT_1_BIT,malevk::MaxPixels*4};
    return VK_SUCCESS;
}
static void VKAPI_CALL sparse(VkPhysicalDevice,VkFormat,VkImageType,VkSampleCountFlagBits,VkImageUsageFlags,
        VkImageTiling,u32* n,VkSparseImageFormatProperties*){*n=0;}
static VkResult VKAPI_CALL createDevice(VkPhysicalDevice handle,const VkDeviceCreateInfo* ci,
        const VkAllocationCallbacks* cb,VkDevice* out){
    auto target=(Physical*)handle;
    if(!target||!out||!ci||ci->sType!=VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO||
       cb||ci->flags||ci->queueCreateInfoCount!=1||!ci->pQueueCreateInfos||
       ci->pQueueCreateInfos->queueFamilyIndex||ci->pQueueCreateInfos->queueCount!=1)
        return VK_ERROR_INITIALIZATION_FAILED;
    if(ci->enabledExtensionCount)return VK_ERROR_EXTENSION_NOT_PRESENT;
    VkPhysicalDeviceFeatures none{};
    if(ci->pEnabledFeatures&&memcmp(ci->pEnabledFeatures,&none,sizeof none))return VK_ERROR_FEATURE_NOT_PRESENT;
    for(auto p=(const VkBaseInStructure*)ci->pNext;p;p=p->pNext)
        if(p->sType!=VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO)return VK_ERROR_FEATURE_NOT_PRESENT;
    if(ci->pQueueCreateInfos->pNext||ci->pQueueCreateInfos->flags)return VK_ERROR_FEATURE_NOT_PRESENT;
    Guest* g=new Guest;
    if(!g)return VK_ERROR_OUT_OF_HOST_MEMORY;
    set_loader_magic_value(g);
    set_loader_magic_value(&g->context.queue);
    *out=VkDevice(g);
    return VK_SUCCESS;
}
}
EXPORT VKAPI_ATTR VkResult VKAPI_CALL vk_icdNegotiateLoaderICDInterfaceVersion(u32* version){
    if(!version||*version<2)return VK_ERROR_INCOMPATIBLE_DRIVER;
    if(*version>5)*version=5;
    return VK_SUCCESS;
}
EXPORT VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vk_icdGetPhysicalDeviceProcAddr(VkInstance,const char*){return nullptr;}
EXPORT VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vk_icdGetInstanceProcAddr(VkInstance i,const char* name){
    if(!name)return nullptr;
#define PROC(n,fn) if(!strcmp(name,#n)){PFN_##n typed=fn;return (PFN_vkVoidFunction)typed;}
    PROC(vkGetInstanceProcAddr,vk_icdGetInstanceProcAddr)
    PROC(vkCreateInstance,discovery::create)
    PROC(vkEnumerateInstanceExtensionProperties,discovery::extensions)
    if(!i)return nullptr;
    PROC(vkDestroyInstance,discovery::destroy)
    PROC(vkEnumeratePhysicalDevices,discovery::devices)
    PROC(vkGetPhysicalDeviceProperties,discovery::properties)
    PROC(vkGetPhysicalDeviceFeatures,discovery::features)
    PROC(vkGetPhysicalDeviceFormatProperties,discovery::formats)
    PROC(vkGetPhysicalDeviceImageFormatProperties,discovery::image)
    PROC(vkGetPhysicalDeviceSparseImageFormatProperties,discovery::sparse)
    PROC(vkGetPhysicalDeviceQueueFamilyProperties,discovery::queues)
    PROC(vkGetPhysicalDeviceMemoryProperties,discovery::memory)
    PROC(vkEnumerateDeviceExtensionProperties,discovery::deviceExtensions)
    PROC(vkCreateDevice,discovery::createDevice)
    PROC(vkGetDeviceProcAddr,vkGetDeviceProcAddr)
#undef PROC

    return vkGetDeviceProcAddr(VkDevice(i),name);
}
