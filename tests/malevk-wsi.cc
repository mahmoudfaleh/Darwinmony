#include <vulkan/vulkan.h>
#include <cassert>
#include <cstdio>
#include "malevk-mesh.h"

int main(){
    const char* inst[]={"VK_KHR_surface","VK_EXT_headless_surface","VK_KHR_get_physical_device_properties2"};
    VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ci.enabledExtensionCount=3;ci.ppEnabledExtensionNames=inst;
    VkInstance instance;
    assert(!vkCreateInstance(&ci,nullptr,&instance));
    auto make=(PFN_vkCreateHeadlessSurfaceEXT)vkGetInstanceProcAddr(instance,"vkCreateHeadlessSurfaceEXT");
    VkHeadlessSurfaceCreateInfoEXT head{VK_STRUCTURE_TYPE_HEADLESS_SURFACE_CREATE_INFO_EXT};
    VkSurfaceKHR surface;
    assert(make&&!make(instance,&head,nullptr,&surface));
    VkPhysicalDevice gpu;
    uint32_t n=1;
    assert(!vkEnumeratePhysicalDevices(instance,&n,&gpu));
    auto props=(PFN_vkGetPhysicalDeviceProperties2KHR)vkGetInstanceProcAddr(instance,"vkGetPhysicalDeviceProperties2KHR");
    VkPhysicalDeviceProperties2 p{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    assert(props);props(gpu,&p);assert(p.properties.limits.maxImageDimension2D>=1280);
    VkBool32 supported;
    assert(!vkGetPhysicalDeviceSurfaceSupportKHR(gpu,0,surface,&supported)&&supported);
    VkSurfaceCapabilitiesKHR caps;
    assert(!vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gpu,surface,&caps));
    VkSurfaceFormatKHR fmt;
    assert(!vkGetPhysicalDeviceSurfaceFormatsKHR(gpu,surface,&n,&fmt));
    VkPresentModeKHR mode;
    assert(!vkGetPhysicalDeviceSurfacePresentModesKHR(gpu,surface,&n,&mode));
    const char* ext="VK_KHR_swapchain";
    float priority=1;
    VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,nullptr,0,0,1,&priority};
    VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    dc.queueCreateInfoCount=1;dc.pQueueCreateInfos=&q;
    dc.enabledExtensionCount=1;dc.ppEnabledExtensionNames=&ext;
    VkDevice d;
    assert(!vkCreateDevice(gpu,&dc,nullptr,&d));
    VkQueue queue;
    vkGetDeviceQueue(d,0,0,&queue);
    VkSwapchainCreateInfoKHR sc{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    sc.surface=surface;sc.minImageCount=caps.minImageCount;
    sc.imageFormat=fmt.format;sc.imageColorSpace=fmt.colorSpace;
    sc.imageExtent={1280,720};sc.imageArrayLayers=1;
    sc.preTransform=caps.currentTransform;sc.compositeAlpha=VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    sc.presentMode=mode;sc.imageUsage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    VkSwapchainKHR chain;
    assert(!vkCreateSwapchainKHR(d,&sc,nullptr,&chain));
    VkImage images[4];
    n=1;assert(vkGetSwapchainImagesKHR(d,chain,&n,images)==VK_INCOMPLETE);
    n=4;assert(!vkGetSwapchainImagesKHR(d,chain,&n,images)&&n==2&&images[0]!=images[1]);
    VkAttachmentDescription attachment{};
    attachment.format=fmt.format;attachment.samples=VK_SAMPLE_COUNT_1_BIT;
    attachment.loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;attachment.storeOp=VK_ATTACHMENT_STORE_OP_STORE;
    attachment.finalLayout=VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    VkAttachmentReference ref{0,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sub{};sub.colorAttachmentCount=1;sub.pColorAttachments=&ref;
    VkRenderPassCreateInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,nullptr,0,1,&attachment,1,&sub};
    VkRenderPass pass;
    assert(!vkCreateRenderPass(d,&rp,nullptr,&pass));
    VkCommandPoolCreateInfo pc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    VkCommandPool pool;
    assert(!vkCreateCommandPool(d,&pc,nullptr,&pool));
    VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,nullptr,pool,VK_COMMAND_BUFFER_LEVEL_PRIMARY,1};
    VkCommandBuffer cmd;
    assert(!vkAllocateCommandBuffers(d,&alloc,&cmd));
    VkSemaphoreCreateInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    VkSemaphore acquired,done;
    assert(!vkCreateSemaphore(d,&si,nullptr,&acquired));
    assert(!vkCreateSemaphore(d,&si,nullptr,&done));
    VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    VkFence f;
    assert(!vkCreateFence(d,&fi,nullptr,&f));
    {
    MeshTest mesh(d,pass,vkGetDeviceProcAddr);
    for(unsigned frame=0;frame<32;frame++){
        uint32_t index;
        assert(!vkAcquireNextImageKHR(d,chain,UINT64_MAX,acquired,VK_NULL_HANDLE,&index));
        assert(index==frame%2);
        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image=images[index];vi.viewType=VK_IMAGE_VIEW_TYPE_2D;vi.format=fmt.format;
        vi.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
        VkImageView view;
        assert(!vkCreateImageView(d,&vi,nullptr,&view));
        VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,nullptr,0,pass,1,&view,1280,720,1};
        VkFramebuffer target;
        assert(!vkCreateFramebuffer(d,&fb,nullptr,&target));
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        assert(!vkBeginCommandBuffer(cmd,&begin));
        VkClearValue color{};color.color.float32[frame%3]=1;color.color.float32[3]=1;
        VkRenderPassBeginInfo bi{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,nullptr,pass,target,{{0,0},sc.imageExtent},1,&color};
        vkCmdBeginRenderPass(cmd,&bi,VK_SUBPASS_CONTENTS_INLINE);
        if(frame%2)mesh.draw(cmd);
        vkCmdEndRenderPass(cmd);
        assert(!vkEndCommandBuffer(cmd));
        VkPipelineStageFlags stage=VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        VkSubmitInfo batch{VK_STRUCTURE_TYPE_SUBMIT_INFO,nullptr,1,&acquired,&stage,1,&cmd,1,&done};
        assert(vkWaitForFences(d,1,&f,true,0)==VK_TIMEOUT);
        assert(!vkQueueSubmit(queue,1,&batch,f));
        assert(!vkWaitForFences(d,1,&f,true,0));
        assert(!vkResetFences(d,1,&f));
        VkResult result=VK_NOT_READY;
        VkPresentInfoKHR show{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,nullptr,1,&done,1,&chain,&index,&result};
        assert(!vkQueuePresentKHR(queue,&show)&&!result);
        assert(!vkResetCommandPool(d,pool,0));
        vkDestroyFramebuffer(d,target,nullptr);
        vkDestroyImageView(d,view,nullptr);
    }
    }
    sc.oldSwapchain=chain;
    assert(!vkCreateSwapchainKHR(d,&sc,nullptr,&chain));
    assert(vkAcquireNextImageKHR(d,sc.oldSwapchain,0,acquired,VK_NULL_HANDLE,&n)==VK_ERROR_OUT_OF_DATE_KHR);
    vkDestroySwapchainKHR(d,sc.oldSwapchain,nullptr);
    vkDestroySwapchainKHR(d,chain,nullptr);
    vkDestroySemaphore(d,done,nullptr);vkDestroySemaphore(d,acquired,nullptr);
    vkDestroyFence(d,f,nullptr);vkDestroyCommandPool(d,pool,nullptr);
    vkDestroyRenderPass(d,pass,nullptr);vkDestroyDevice(d,nullptr);
    vkDestroySurfaceKHR(instance,surface,nullptr);vkDestroyInstance(instance,nullptr);
    puts("System loader: 32 headless KHR clear/draw/present cycles, sync and recreation passed");
}
