// Android owns the Vulkan device. A host-signalled timeline tracks D_DONE.
// Exporting a SYNC_FD transfers the fence payload and resets the VkFence.
#include "malemony.h"
#include <vulkan/vulkan.h>

namespace malemony {
struct Clock {
    VkInstance instance{};
    VkDevice device{};
    VkQueue queue{};
    VkSemaphore timeline{};
    VkFence fence{};
    PFN_vkGetFenceFdKHR getFd{};
    u64 submitted=0,done=0;
    ~Clock() {
        if(device) {
            if(submitted>done) signal(submitted);
            vkDeviceWaitIdle(device);
            vkDestroyFence(device,fence,nullptr);
            vkDestroySemaphore(device,timeline,nullptr);
            vkDestroyDevice(device,nullptr);
        }
        if(instance) vkDestroyInstance(instance,nullptr);
    }
    bool init() {
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        app.apiVersion=VK_API_VERSION_1_2;
        VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        ci.pApplicationInfo=&app;
        if(vkCreateInstance(&ci,nullptr,&instance)) return false;
        VkPhysicalDevice devices[8];
        uint32_t count=8;
        if(vkEnumeratePhysicalDevices(instance,&count,devices)) return false;
        for(unsigned i=0;i<count;i++) {
            VkPhysicalDeviceProperties props;
            vkGetPhysicalDeviceProperties(devices[i],&props);
            if(props.apiVersion<VK_API_VERSION_1_2 || strcmp(props.deviceName,"Maleoon 920A")) continue;
            return open(devices[i]);
        }
        return false;
    }
    bool open(VkPhysicalDevice gpu) {
        VkPhysicalDeviceTimelineSemaphoreFeatures feature{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TIMELINE_SEMAPHORE_FEATURES};
        VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,&feature};
        vkGetPhysicalDeviceFeatures2(gpu,&features);
        if(!feature.timelineSemaphore) return false;
        VkPhysicalDeviceExternalFenceInfo info{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_FENCE_INFO};
        info.handleType=VK_EXTERNAL_FENCE_HANDLE_TYPE_SYNC_FD_BIT;
        VkExternalFenceProperties props{VK_STRUCTURE_TYPE_EXTERNAL_FENCE_PROPERTIES};
        vkGetPhysicalDeviceExternalFenceProperties(gpu,&info,&props);
        if(!(props.externalFenceFeatures&VK_EXTERNAL_FENCE_FEATURE_EXPORTABLE_BIT)) return false;
        uint32_t n=16,q=0;
        VkQueueFamilyProperties families[16];
        vkGetPhysicalDeviceQueueFamilyProperties(gpu,&n,families);
        while(q<n && !(families[q].queueFlags&VK_QUEUE_GRAPHICS_BIT)) ++q;
        if(q==n) return false;
        float priority=1;
        VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,nullptr,0,q,1,&priority};
        VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,&feature};
        const char* ext=VK_KHR_EXTERNAL_FENCE_FD_EXTENSION_NAME;
        dc.enabledExtensionCount=1; dc.ppEnabledExtensionNames=&ext;
        dc.queueCreateInfoCount=1; dc.pQueueCreateInfos=&qi;
        if(vkCreateDevice(gpu,&dc,nullptr,&device)) return false;
        vkGetDeviceQueue(device,q,0,&queue);
        getFd=(PFN_vkGetFenceFdKHR)vkGetDeviceProcAddr(device,"vkGetFenceFdKHR");
        VkSemaphoreTypeCreateInfo type{VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO,nullptr,VK_SEMAPHORE_TYPE_TIMELINE,0};
        VkSemaphoreCreateInfo sc{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO,&type};
        VkExportFenceCreateInfo ex{VK_STRUCTURE_TYPE_EXPORT_FENCE_CREATE_INFO,nullptr,VK_EXTERNAL_FENCE_HANDLE_TYPE_SYNC_FD_BIT};
        VkFenceCreateInfo fc{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO,&ex};
        return getFd && !vkCreateSemaphore(device,&sc,nullptr,&timeline) && !vkCreateFence(device,&fc,nullptr,&fence);
    }
    int pending(u64 value) {
        if(value<=submitted || value<=done || value-done>64) return -1;
        VkTimelineSemaphoreSubmitInfo wait{VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO};
        wait.waitSemaphoreValueCount=1; wait.pWaitSemaphoreValues=&value;
        VkPipelineStageFlags stage=VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO,&wait};
        submit.waitSemaphoreCount=1; submit.pWaitSemaphores=&timeline; submit.pWaitDstStageMask=&stage;
        if(vkQueueSubmit(queue,1,&submit,fence)) return -1;
        submitted=value;
        VkFenceGetFdInfoKHR info{VK_STRUCTURE_TYPE_FENCE_GET_FD_INFO_KHR,nullptr,fence,VK_EXTERNAL_FENCE_HANDLE_TYPE_SYNC_FD_BIT};
        int fd=-1;
        return getFd(device,&info,&fd) ? -1 : fd;
    }
    bool signal(u64 value) {
        if(value<=done || value>submitted) return false;
        VkSemaphoreSignalInfo si{VK_STRUCTURE_TYPE_SEMAPHORE_SIGNAL_INFO,nullptr,timeline,value};
        if(vkSignalSemaphore(device,&si)) return false;
        done=value;
        return true;
    }
};
}
extern "C" __attribute__((visibility("default"))) void malemony_serve(int s) {
    using namespace malemony;
    Clock clock;
    if(!clock.init() || !sendPacket(s,Ready,0)) return;
    Packet p{};
    while(receive(s,p)) {
        if(p.op==Complete) {
            if(!clock.signal(p.seq)) return;
        } else if(p.op==Request) {
            int fd=clock.pending(p.seq);
            if(fd<0) return;
            bool sent=sendPacket(s,Exported,p.seq,fd);
            close(fd);
            if(!sent) return;
        } else return;
    }
}

#ifdef __ANDROID__
#include <jni.h>
// Called from the launcher before selecting a container ICD. Match the
// compositor's device and timeline requirements and the renderer's imports.
extern "C" JNIEXPORT jboolean JNICALL Java_moe_n4tsu_ash_Gpu_supported(JNIEnv*,jclass){
    if(access("/dev/hvgr0",R_OK|W_OK))return JNI_FALSE;
    malemony::Clock clock;
    if(!clock.init())return JNI_FALSE;
    VkPhysicalDevice devices[8];
    uint32_t n=8;
    if(vkEnumeratePhysicalDevices(clock.instance,&n,devices))return JNI_FALSE;
    for(uint32_t i=0;i<n;i++){
        VkPhysicalDeviceProperties p;
        vkGetPhysicalDeviceProperties(devices[i],&p);
        if(strcmp(p.deviceName,"Maleoon 920A"))continue;
        VkExtensionProperties ext[512];
        uint32_t count=512;
        if(vkEnumerateDeviceExtensionProperties(devices[i],nullptr,&count,ext))return JNI_FALSE;
        bool ahb=false,foreign=false;
        for(uint32_t j=0;j<count;j++){
            ahb|=!strcmp(ext[j].extensionName,"VK_ANDROID_external_memory_android_hardware_buffer");
            foreign|=!strcmp(ext[j].extensionName,"VK_EXT_queue_family_foreign");
        }
        return ahb&&foreign;
    }
    return JNI_FALSE;
}
#endif
