#include <vulkan/vulkan.h>
#include <string>
#include <vector>
#include <cstring>
#include <cstdio>
#ifdef __ANDROID__
#include <jni.h>
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#endif

using std::string;
using std::to_string;
#define TRY(call) do { VkResult r=(call); if(r!=VK_SUCCESS) { \
    out += string(#call).substr(0,string(#call).find('('))+" returned "+to_string(r)+"\n"; return false; } } while(0)

#ifdef __ANDROID__
#include <vulkan/vulkan_android.h>
#include "bridge.h"
#endif

struct Test {
#ifdef __ANDROID__
    Bridge bridge;
#endif
    VkInstance instance{};
    VkDevice device{};
    VkImage image{};
    VkDeviceMemory memory{};
    VkCommandPool pool{};
    VkFence fence{};
    string out;

    ~Test() {
        if(device) {
            if(shared) vkDeviceWaitIdle(device);
            vkDestroyFence(device,fence,nullptr);
            vkDestroyCommandPool(device,pool,nullptr);
            vkDestroyImage(device,image,nullptr);
            vkFreeMemory(device,memory,nullptr);
            vkDestroyDevice(device,nullptr);
        }
        if(instance) vkDestroyInstance(instance,nullptr);
    }

    bool shared=false;
    bool run() {
        VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        app.apiVersion=VK_API_VERSION_1_1;
        if(shared) ci.pApplicationInfo=&app;
        TRY(vkCreateInstance(&ci,nullptr,&instance));
        uint32_t count=0;
        TRY(vkEnumeratePhysicalDevices(instance,&count,nullptr));
        if(!count) { out+="No Vulkan device\n"; return false; }
        std::vector<VkPhysicalDevice> devices(count);
        TRY(vkEnumeratePhysicalDevices(instance,&count,devices.data()));
        auto gpu=devices.front();
        VkPhysicalDeviceProperties props;
        vkGetPhysicalDeviceProperties(gpu,&props);
        out+=string(props.deviceName)+" · Vulkan "+to_string(VK_VERSION_MAJOR(props.apiVersion))+
            "."+to_string(VK_VERSION_MINOR(props.apiVersion))+"\n";
        if(props.deviceType==VK_PHYSICAL_DEVICE_TYPE_CPU) out+="CPU renderer\n";
        TRY(vkEnumerateDeviceExtensionProperties(gpu,nullptr,&count,nullptr));
        std::vector<VkExtensionProperties> extensions(count);
        TRY(vkEnumerateDeviceExtensionProperties(gpu,nullptr,&count,extensions.data()));
        for(auto name:{"VK_ANDROID_external_memory_android_hardware_buffer",
                       "VK_EXT_external_memory_dma_buf","VK_EXT_image_drm_format_modifier",
                       "VK_KHR_external_memory_fd","VK_KHR_external_semaphore_fd",
                       "VK_KHR_external_fence_fd"}) {
            bool has=false;
            for(auto &e:extensions) if(!strcmp(name,e.extensionName)) has=true;
            out+=string(has?"YES  ":"NO  ")+name+"\n";
        }
        vkGetPhysicalDeviceQueueFamilyProperties(gpu,&count,nullptr);
        std::vector<VkQueueFamilyProperties> families(count);
        vkGetPhysicalDeviceQueueFamilyProperties(gpu,&count,families.data());
        uint32_t q=0;
        while(q<count && !(families[q].queueFlags&VK_QUEUE_GRAPHICS_BIT)) ++q;
        if(q==count) { out+="No graphics queue\n"; return false; }
        float priority=1;
        VkDeviceQueueCreateInfo queueInfo{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
        queueInfo.queueFamilyIndex=q; queueInfo.queueCount=1; queueInfo.pQueuePriorities=&priority;
        VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
        dc.queueCreateInfoCount=1; dc.pQueueCreateInfos=&queueInfo;
        const char* required[]={"VK_ANDROID_external_memory_android_hardware_buffer",
                                "VK_EXT_queue_family_foreign","VK_KHR_external_fence_fd"};
        if(shared) {
            if(props.apiVersion<VK_API_VERSION_1_1) return false;
            for(auto name:required) {
                bool found=false;
                for(auto &e:extensions) if(!strcmp(name,e.extensionName)) found=true;
                if(!found) { out+=string("Missing ")+name+"\n"; return false; }
            }
            dc.enabledExtensionCount=3; dc.ppEnabledExtensionNames=required;
        }
        TRY(vkCreateDevice(gpu,&dc,nullptr,&device));
        VkQueue queue;
        vkGetDeviceQueue(device,q,0,&queue);

        constexpr unsigned W=257,H=129;
        VkImageCreateInfo im{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        im.imageType=VK_IMAGE_TYPE_2D; im.format=VK_FORMAT_R8G8B8A8_UNORM;
        im.extent={W,H,1}; im.mipLevels=im.arrayLayers=1;
        im.samples=VK_SAMPLE_COUNT_1_BIT; im.tiling=VK_IMAGE_TILING_LINEAR;
        im.usage=VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        VkSubresourceLayout layout{};
#ifdef __ANDROID__
        if(shared) {
            if(!bridge.allocate(out)) return false;
            auto getProps=(PFN_vkGetAndroidHardwareBufferPropertiesANDROID)
                vkGetDeviceProcAddr(device,"vkGetAndroidHardwareBufferPropertiesANDROID");
            if(!getProps) return false;
            VkAndroidHardwareBufferPropertiesANDROID ahb{VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_PROPERTIES_ANDROID};
            TRY(getProps(device,bridge.received,&ahb));
            if(!ahb.memoryTypeBits) return false;
            VkExternalMemoryImageCreateInfo external{VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO};
            external.handleTypes=VK_EXTERNAL_MEMORY_HANDLE_TYPE_ANDROID_HARDWARE_BUFFER_BIT_ANDROID;
            im.pNext=&external;
            im.extent={bridge.desc.width,bridge.desc.height,1};
            im.tiling=VK_IMAGE_TILING_OPTIMAL;
            im.usage|=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_SAMPLED_BIT;
            TRY(vkCreateImage(device,&im,nullptr,&image));
            VkMemoryDedicatedAllocateInfo dedicated{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO};
            dedicated.image=image;
            VkImportAndroidHardwareBufferInfoANDROID importInfo{
                VK_STRUCTURE_TYPE_IMPORT_ANDROID_HARDWARE_BUFFER_INFO_ANDROID,&dedicated,bridge.received};
            VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,&importInfo,
                ahb.allocationSize,(uint32_t)__builtin_ctz(ahb.memoryTypeBits)};
            TRY(vkAllocateMemory(device,&allocation,nullptr,&memory));
            TRY(vkBindImageMemory(device,image,memory,0));
            out+="PASS · Vulkan AHB import\n";
        } else
#endif
        {
            TRY(vkCreateImage(device,&im,nullptr,&image));
            VkMemoryRequirements req;
            vkGetImageMemoryRequirements(device,image,&req);
            VkPhysicalDeviceMemoryProperties mp;
            vkGetPhysicalDeviceMemoryProperties(gpu,&mp);
            uint32_t i=0;
            for(;i<mp.memoryTypeCount;i++)
                if((req.memoryTypeBits&(1u<<i)) &&
                   (mp.memoryTypes[i].propertyFlags&VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)) break;
            if(i==mp.memoryTypeCount) { out+="No mappable linear image\n"; return false; }
            VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,nullptr,req.size,i};
            TRY(vkAllocateMemory(device,&alloc,nullptr,&memory));
            TRY(vkBindImageMemory(device,image,memory,0));
            VkImageSubresource sub{VK_IMAGE_ASPECT_COLOR_BIT,0,0};
            vkGetImageSubresourceLayout(device,image,&sub,&layout);
            out+="RGBA8 257 × 129 · row bytes "+to_string(layout.rowPitch)+"\n";
        }
        VkCommandPoolCreateInfo pc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,nullptr,0,q};
        TRY(vkCreateCommandPool(device,&pc,nullptr,&pool));
        VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,nullptr,
                                        pool,VK_COMMAND_BUFFER_LEVEL_PRIMARY,1};
        VkCommandBuffer cmd;
        TRY(vkAllocateCommandBuffers(device,&ca,&cmd));
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        TRY(vkBeginCommandBuffer(cmd,&begin));
        VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        b.image=image; b.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
        b.srcQueueFamilyIndex=b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
        b.newLayout=VK_IMAGE_LAYOUT_GENERAL; b.dstAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_TRANSFER_BIT,
                             0,0,nullptr,0,nullptr,1,&b);
        VkClearColorValue color={{1,0,1,1}};
        vkCmdClearColorImage(cmd,image,b.newLayout,&color,1,&b.subresourceRange);
        b.oldLayout=b.newLayout; b.srcAccessMask=b.dstAccessMask; b.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
        if(shared) {
            b.srcQueueFamilyIndex=q;
            b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_FOREIGN_EXT;
            b.dstAccessMask=0;
        }
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,
                             0,0,nullptr,0,nullptr,1,&b);
        TRY(vkEndCommandBuffer(cmd));
        VkFenceCreateInfo fc{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        VkExportFenceCreateInfo exportInfo{VK_STRUCTURE_TYPE_EXPORT_FENCE_CREATE_INFO};
        exportInfo.handleTypes=VK_EXTERNAL_FENCE_HANDLE_TYPE_SYNC_FD_BIT;
        if(shared) fc.pNext=&exportInfo;
        TRY(vkCreateFence(device,&fc,nullptr,&fence));
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.commandBufferCount=1; submit.pCommandBuffers=&cmd;
        TRY(vkQueueSubmit(queue,1,&submit,fence));
#ifdef __ANDROID__
        if(shared) {
            auto getFd=(PFN_vkGetFenceFdKHR)vkGetDeviceProcAddr(device,"vkGetFenceFdKHR");
            if(!getFd) return false;
            VkFenceGetFdInfoKHR info{VK_STRUCTURE_TYPE_FENCE_GET_FD_INFO_KHR,nullptr,fence,
                                     VK_EXTERNAL_FENCE_HANDLE_TYPE_SYNC_FD_BIT};
            int fd=-1;
            TRY(getFd(device,&info,&fd));
            return bridge.verify(fd,out);
        }
#endif
        TRY(vkWaitForFences(device,1,&fence,VK_TRUE,UINT64_MAX));
        void *ptr;
        TRY(vkMapMemory(device,memory,0,VK_WHOLE_SIZE,0,&ptr));
        VkMappedMemoryRange range{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,nullptr,memory,0,VK_WHOLE_SIZE};
        VkResult status=vkInvalidateMappedMemoryRanges(device,1,&range);
        bool ok=status==VK_SUCCESS;
        for(unsigned y=0;y<H && ok;y++) {
            auto row=(unsigned char*)ptr+layout.offset+y*layout.rowPitch;
            for(unsigned x=0;x<W;x++) if(memcmp(row+4*x,"\xff\x00\xff\xff",4)) { ok=false; break; }
        }
        vkUnmapMemory(device,memory);
        out+=ok?"PASS · host Vulkan clear, fence and readback\n":"FAIL · host readback\n";
        return ok;
    }
};
#ifdef __ANDROID__
#include "buffer.h"
static string renderer() {
    EGLDisplay display=eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if(!eglInitialize(display,nullptr,nullptr)) return "EGL unavailable";
    EGLint attrs[]={EGL_RENDERABLE_TYPE,EGL_OPENGL_ES2_BIT,
                    EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_NONE};
    EGLConfig config;
    EGLint count=0;
    string result="GLES unavailable";
    if(eglChooseConfig(display,attrs,&config,1,&count) && count) {
        EGLint size[]={EGL_WIDTH,1,EGL_HEIGHT,1,EGL_NONE};
        EGLint version[]={EGL_CONTEXT_CLIENT_VERSION,2,EGL_NONE};
        auto surface=eglCreatePbufferSurface(display,config,size);
        auto context=eglCreateContext(display,config,EGL_NO_CONTEXT,version);
        if(context && surface && eglMakeCurrent(display,surface,surface,context)) {
            auto name=glGetString(GL_RENDERER);
            if(name) result=string("GLES ")+(const char*)name;
            result+="\n"+bufferTest(display);
            eglMakeCurrent(display,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
        }
        if(context) eglDestroyContext(display,context);
        if(surface) eglDestroySurface(display,surface);
    }
    eglTerminate(display);
    return result;
}
extern "C" JNIEXPORT jstring JNICALL Java_org_darwinmony_probe_Check_probe(JNIEnv *env,jclass) {
    Test t;
    t.shared=true;
    t.out=renderer()+"\n";
    if(!t.run()) t.out+="Shared Vulkan test did not pass";
    else t.out+=test_composer();
    return env->NewStringUTF(t.out.c_str());
}
#else
int main() { Test t; bool ok=t.run(); puts(t.out.c_str()); return !ok; }
#endif
