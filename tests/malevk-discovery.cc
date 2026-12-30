// Run with only the private test ICD manifest in VK_DRIVER_FILES.
#include <vulkan/vulkan.h>
#include <cstdio>
int main(){
    VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    VkInstance instance{};
    VkResult r=vkCreateInstance(&ci,nullptr,&instance);
    if(r){printf("create failed %d\n",r);return 1;}
    uint32_t count=0;
    r=vkEnumeratePhysicalDevices(instance,&count,nullptr);
    vkDestroyInstance(instance,nullptr);
    printf("Vulkan loader created instance, unattached devices %u, result %d\n",count,r);
    return count || (r!=VK_SUCCESS && r!=VK_ERROR_INITIALIZATION_FAILED);
}
