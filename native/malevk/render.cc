#include "malevk.h"
#include <vulkan/vulkan.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <errno.h>
#ifdef __ANDROID__
#include <android/hardware_buffer.h>
#include <vulkan/vulkan_android.h>
#endif

#define CHECK(call) do { VkResult result=(call); if(result!=VK_SUCCESS)return result; } while(0)
#include "validate.h"
#include "texture.h"
#include "malevk-rows.h"
#include <new>
namespace malevk {
static const u32 vs[]={
#include "flat.vert.inc"
};
static const u32 fs[]={
#include "flat.frag.inc"
};
struct PipelineState {
    Texture textures[MaxSamples]{};
    Texture* array=nullptr;
    Geometry geometry{};
    VkBuffer mesh{};
    VkDescriptorBufferInfo ranges[MaxBlocks]{};
    VkDeviceMemory meshMemory{};
    void* mapped=nullptr;
    VkShaderModule shaders[2]{};
    VkPipelineLayout layout{};
    VkPipeline pipeline{};
    bool inBounds(const Op& op)const{
        auto d=op.data;
        if(op.code==Draw)return !geometry.topology;
        if(op.code!=DrawArrays&&op.code!=DrawIndexed)return true;
        if(!geometry.topology)return false;
        u32 limit=0x7fffffffu;
        for(auto s:geometry.streams)if(s.count){
            if(s.rate){if(d[3]+d[1]>s.count)return false;}
            else if(limit>s.count)limit=s.count;
        }
        if(op.code==DrawArrays)return d[2]+d[0]<=limit;
        if(d[2]+d[0]>geometry.indices/4)return false;
        auto indices=(const u32*)mapped+geometry.vertices/4+d[2];
        for(u32 j=0;j<d[0];j++){
            i64_ index=i64_(indices[j])+int32_t(d[4]);
            if(index<0||index>=limit)return false;
        }
        return true;
    }
    void releasePipeline(VkDevice dev){
        if(mapped)vkUnmapMemory(dev,meshMemory);
        vkDestroyBuffer(dev,mesh,nullptr);
        vkFreeMemory(dev,meshMemory,nullptr);
        mesh={};meshMemory={};mapped=nullptr;
        vkDestroyPipeline(dev,pipeline,nullptr); pipeline={};
        vkDestroyPipelineLayout(dev,layout,nullptr); layout={};
        for(auto& shader:shaders){vkDestroyShaderModule(dev,shader,nullptr);shader={};}
        for(auto& t:textures)t.release();
        if(array){
            for(u32 i=0;i<geometry.tableCount;i++)array[i].release();
            delete[] array;array=nullptr;
        }
        geometry={};
    }
};
struct Renderer : PipelineState {
    PipelineState extra[MaxPrograms-1]{};
    PipelineState& slot(u32 id){return id?extra[id-1]:static_cast<PipelineState&>(*this);}
    bool independent=false,robust=false,dynamic=false,nonUniform=false,runtime=false;
    u32 ordinaryLimit=0,updateLimit=0;
    VkResult loadGeometry(const Upload& u){
        auto data=u.data+(u.vsBytes+u.fsBytes)/4;
        memcpy(&geometry,data,sizeof geometry);
        u32 bytes=geometry.vertices+geometry.indices;
        const u32 meshBytes=bytes;
        if(geometry.blocks&&!robust)return VK_ERROR_FEATURE_NOT_PRESENT;
        for(u32 i=0;i<geometry.blocks;i++){
            // 256 satisfies Vulkan's maximum required uniform/storage alignment.
            bytes=(bytes+255u)&~255u;
            ranges[i]={VK_NULL_HANDLE,bytes,geometry.buffers[i].bytes};
            bytes+=geometry.buffers[i].bytes;
        }
        if(!bytes)return VK_SUCCESS;
        VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size=bytes;info.usage=VK_BUFFER_USAGE_VERTEX_BUFFER_BIT|VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
        if(geometry.blocks)info.usage|=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
        CHECK(vkCreateBuffer(dev,&info,nullptr,&mesh));
        VkMemoryRequirements req;
        vkGetBufferMemoryRequirements(dev,mesh,&req);
        Texture allocator;allocator.dev=dev;
        CHECK(allocator.allocate(memoryTypes,req,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,&meshMemory));
        CHECK(vkBindBufferMemory(dev,mesh,meshMemory,0));
        CHECK(vkMapMemory(dev,meshMemory,0,bytes,0,&mapped));
        auto src=(const u8*)data+sizeof geometry;
        memset(mapped,0,bytes);
        memcpy(mapped,src,meshBytes);
        src+=meshBytes+geometry.imageBytes();
        for(u32 i=0;i<geometry.blocks;i++){
            auto& r=ranges[i];r.buffer=mesh;
            memcpy((u8*)mapped+r.offset,src,r.range);
            src+=r.range;
        }
        return VK_SUCCESS;
    }
    VkPhysicalDeviceMemoryProperties memoryTypes{};
    VkInstance instance{};
    VkPhysicalDevice gpu{};
    VkDevice dev{};
    VkQueue queue{};
    u32 family=0,w=0,h=0;
    VkImage image{};
    VkDeviceMemory mem{};
    VkImageView view{};
    VkRenderPass pass{},loadPass{},partialPass{};
    VkFramebuffer fb{};
    VkCommandPool pool{};
    VkCommandBuffer cmd{};
    VkFence fence{};
    VkBuffer scratch{};
    VkDeviceMemory scratchMemory{};
    void* pixels=nullptr;
    Route route{};
    Texture aux{};
    u32 localBytes=0,auxBytes=0,auxOffset=0;
    u8* auxPixels(){return (u8*)pixels+auxOffset;}
    bool preload=false;
    VkResult localImage(VkImageCreateInfo& im,VkMemoryAllocateInfo& alloc){
        im.usage|=VK_IMAGE_USAGE_TRANSFER_DST_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        CHECK(vkCreateImage(dev,&im,nullptr,&image));
        VkMemoryRequirements req{};
        vkGetImageMemoryRequirements(dev,image,&req);
        u32 i=0;
        for(;i<memoryTypes.memoryTypeCount;i++){
            auto flags=memoryTypes.memoryTypes[i].propertyFlags;
            if((req.memoryTypeBits&(1u<<i))&&!(flags&(VK_MEMORY_PROPERTY_PROTECTED_BIT|VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT)))break;
        }
        if(i==memoryTypes.memoryTypeCount)return VK_ERROR_FEATURE_NOT_PRESENT;
        alloc.allocationSize=req.size;alloc.memoryTypeIndex=i;
        VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size=auxBytes?auxOffset+auxBytes:localBytes;
        info.usage=VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        CHECK(vkCreateBuffer(dev,&info,nullptr,&scratch));
        vkGetBufferMemoryRequirements(dev,scratch,&req);
        Texture allocator;allocator.dev=dev;
        CHECK(allocator.allocate(memoryTypes,req,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT,&scratchMemory));
        CHECK(vkBindBufferMemory(dev,scratch,scratchMemory,0));
        return vkMapMemory(dev,scratchMemory,0,VK_WHOLE_SIZE,0,&pixels);
    }
    void copyLocal(bool upload){
        copyPlane(upload,image,0);
        if(auxBytes)copyPlane(upload,aux.image,auxOffset);
    }
    void copyPlane(bool upload,VkImage plane,u32 offset){
        VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        b.srcQueueFamilyIndex=b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
        b.image=plane;b.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
        b.oldLayout=upload?VK_IMAGE_LAYOUT_UNDEFINED:VK_IMAGE_LAYOUT_GENERAL;
        b.newLayout=upload?VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        b.srcAccessMask=upload?0:(VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT|VK_ACCESS_INPUT_ATTACHMENT_READ_BIT|VK_ACCESS_TRANSFER_WRITE_BIT);
        b.dstAccessMask=upload?VK_ACCESS_TRANSFER_WRITE_BIT:VK_ACCESS_TRANSFER_READ_BIT;
        vkCmdPipelineBarrier(cmd,upload?VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT:VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT,0,0,nullptr,0,nullptr,1,&b);
        VkBufferImageCopy region{};region.bufferOffset=offset;
        region.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};region.imageExtent={w,h,1};
        if(upload){
            vkCmdCopyBufferToImage(cmd,scratch,plane,b.newLayout,1,&region);
            b.oldLayout=b.newLayout;b.newLayout=VK_IMAGE_LAYOUT_GENERAL;
            b.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
            b.dstAccessMask=VK_ACCESS_COLOR_ATTACHMENT_READ_BIT|VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT|VK_ACCESS_INPUT_ATTACHMENT_READ_BIT;
            vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT|
                VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,0,0,nullptr,0,nullptr,1,&b);
        }else{
            vkCmdCopyImageToBuffer(cmd,plane,b.newLayout,scratch,1,&region);
            VkMemoryBarrier ready{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
            ready.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;ready.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
            vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&ready,0,nullptr,0,nullptr);
        }
    }
    ~Renderer(){
        if(dev){
            vkDeviceWaitIdle(dev);
            if(pixels)vkUnmapMemory(dev,scratchMemory);
            vkDestroyBuffer(dev,scratch,nullptr);
            vkFreeMemory(dev,scratchMemory,nullptr);
            vkDestroyFence(dev,fence,nullptr);
            vkDestroyCommandPool(dev,pool,nullptr);
            for(u32 i=0;i<MaxPrograms;i++)slot(i).releasePipeline(dev);

            vkDestroyFramebuffer(dev,fb,nullptr);
            vkDestroyRenderPass(dev,partialPass,nullptr);
            vkDestroyRenderPass(dev,loadPass,nullptr);
            vkDestroyRenderPass(dev,pass,nullptr);
            aux.release();
            vkDestroyImageView(dev,view,nullptr);
            vkDestroyImage(dev,image,nullptr);
            vkFreeMemory(dev,mem,nullptr);
            vkDestroyDevice(dev,nullptr);
        }
        if(instance)vkDestroyInstance(instance,nullptr);
    }
    VkResult init(void* target,u32 width,u32 height,bool probe=false,const DMsg* local=nullptr){
        w=width; h=height;
        if(!w||!h||w>16384||h>16384)return VK_ERROR_FORMAT_NOT_SUPPORTED;
        if(local){
            if(w>4096||h>4096||local->n>1||
               (local->fmt!=VK_FORMAT_R8_UNORM&&local->fmt!=VK_FORMAT_R8G8B8A8_UNORM&&local->fmt!=VK_FORMAT_B8G8R8A8_UNORM))
                return VK_ERROR_FORMAT_NOT_SUPPORTED;
            localBytes=w*h*(local->fmt==VK_FORMAT_R8_UNORM?1:4);
            if(localBytes!=local->size)return VK_ERROR_FORMAT_NOT_SUPPORTED;
            preload=local->n;
            route.bits=u32(local->usage);
            if(local->usage!=route.bits||!route.valid())return VK_ERROR_FORMAT_NOT_SUPPORTED;
            if(route.bits){
                if(local->stride!=VK_FORMAT_R8_UNORM&&local->stride!=VK_FORMAT_R8G8B8A8_UNORM&&
                   local->stride!=VK_FORMAT_B8G8R8A8_UNORM)return VK_ERROR_FORMAT_NOT_SUPPORTED;
                auxBytes=w*h*(local->stride==VK_FORMAT_R8_UNORM?1:4);
                auxOffset=(localBytes+3u)&~3u;
                if(local->seq!=auxBytes||(route.loads()&&!preload))return VK_ERROR_FORMAT_NOT_SUPPORTED;
            }else if(local->seq||local->stride)return VK_ERROR_FORMAT_NOT_SUPPORTED;
        }
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        app.apiVersion=VK_API_VERSION_1_1;
        VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        ci.pApplicationInfo=&app;
        CHECK(vkCreateInstance(&ci,nullptr,&instance));
        VkPhysicalDevice devices[8];
        u32 n=8;
        CHECK(vkEnumeratePhysicalDevices(instance,&n,devices));
        for(u32 i=0;i<n;i++){
            VkPhysicalDeviceProperties p;
            vkGetPhysicalDeviceProperties(devices[i],&p);
#ifdef __ANDROID__
            if(strcmp(p.deviceName,"Maleoon 920A"))continue;
#endif
            if(p.apiVersion>=VK_API_VERSION_1_1){gpu=devices[i];break;}
        }
        if(!gpu)return VK_ERROR_INCOMPATIBLE_DRIVER;
        VkQueueFamilyProperties families[32];
        n=32; vkGetPhysicalDeviceQueueFamilyProperties(gpu,&n,families);
        while(family<n && !(families[family].queueFlags&VK_QUEUE_GRAPHICS_BIT))family++;
        if(family==n)return VK_ERROR_FEATURE_NOT_PRESENT;
        float priority=1;
        VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,nullptr,0,family,1,&priority};
        VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
        VkPhysicalDeviceFeatures available{},enabled{};
        vkGetPhysicalDeviceFeatures(gpu,&available);
        robust=available.robustBufferAccess;
        enabled.robustBufferAccess=available.robustBufferAccess;
        independent=enabled.independentBlend=available.independentBlend;
        dynamic=enabled.shaderSampledImageArrayDynamicIndexing=available.shaderSampledImageArrayDynamicIndexing;
        dc.pEnabledFeatures=&enabled;
        dc.queueCreateInfoCount=1; dc.pQueueCreateInfos=&qi;
        const char* ext[3]{};
#ifdef __ANDROID__
        ext[dc.enabledExtensionCount++]="VK_ANDROID_external_memory_android_hardware_buffer";
        ext[dc.enabledExtensionCount++]="VK_EXT_queue_family_foreign";
#endif
        VkExtensionProperties extensions[512];
        n=512;
        auto status=vkEnumerateDeviceExtensionProperties(gpu,nullptr,&n,extensions);
        bool indexing=false;
        if(status==VK_SUCCESS||status==VK_INCOMPLETE)
            for(u32 i=0;i<n;i++)if(!strcmp(extensions[i].extensionName,"VK_EXT_descriptor_indexing"))indexing=true;
        VkPhysicalDeviceDescriptorIndexingFeatures features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES};
        VkPhysicalDeviceDescriptorIndexingProperties limits{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_PROPERTIES};
        VkPhysicalDeviceProperties2 gpuProps{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2,indexing?&limits:nullptr};
        vkGetPhysicalDeviceProperties2(gpu,&gpuProps);
        auto minimum=[](u32 a,u32 b){return a<b?a:b;};
        auto& l=gpuProps.properties.limits;
        ordinaryLimit=minimum(minimum(l.maxPerStageDescriptorSamplers,l.maxDescriptorSetSamplers),
            minimum(l.maxPerStageDescriptorSampledImages,l.maxDescriptorSetSampledImages));
        ordinaryLimit=minimum(ordinaryLimit,l.maxPerStageResources);
        if(indexing){
            VkPhysicalDeviceFeatures2 query{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,&features};
            vkGetPhysicalDeviceFeatures2(gpu,&query);
            runtime=features.runtimeDescriptorArray;
            nonUniform=features.shaderSampledImageArrayNonUniformIndexing;
            bool update=features.descriptorBindingSampledImageUpdateAfterBind;
            if(update){
                updateLimit=minimum(minimum(limits.maxPerStageDescriptorUpdateAfterBindSamplers,
                    limits.maxDescriptorSetUpdateAfterBindSamplers),minimum(limits.maxPerStageDescriptorUpdateAfterBindSampledImages,
                    limits.maxDescriptorSetUpdateAfterBindSampledImages));
                updateLimit=minimum(updateLimit,limits.maxPerStageUpdateAfterBindResources);
            }
            features={VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES};
            features.shaderSampledImageArrayNonUniformIndexing=nonUniform;
            features.runtimeDescriptorArray=runtime;
            features.descriptorBindingSampledImageUpdateAfterBind=update;
            dc.pNext=&features;
            ext[dc.enabledExtensionCount++]="VK_EXT_descriptor_indexing";
        }
        dc.ppEnabledExtensionNames=ext;
        if(probe)return VK_SUCCESS;
        CHECK(vkCreateDevice(gpu,&dc,nullptr,&dev));
        vkGetDeviceQueue(dev,family,0,&queue);
        vkGetPhysicalDeviceMemoryProperties(gpu,&memoryTypes);
        VkImageCreateInfo im{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        im.imageType=VK_IMAGE_TYPE_2D; im.format=VK_FORMAT_R8G8B8A8_UNORM;
        im.extent={w,h,1}; im.arrayLayers=im.mipLevels=1;
        im.samples=VK_SAMPLE_COUNT_1_BIT; im.usage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT;
        VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        if(local){
            im.format=VkFormat(local->fmt);
            CHECK(localImage(im,alloc));
        }else{
#ifdef __ANDROID__
            auto buffer=(AHardwareBuffer*)target;
            AHardwareBuffer_Desc d{};
            AHardwareBuffer_describe(buffer,&d);
            if(d.format!=AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM || d.width<w || d.height<h ||
               d.layers!=1 || !(d.usage&AHARDWAREBUFFER_USAGE_GPU_COLOR_OUTPUT))return VK_ERROR_FORMAT_NOT_SUPPORTED;
            auto get=(PFN_vkGetAndroidHardwareBufferPropertiesANDROID)
                vkGetDeviceProcAddr(dev,"vkGetAndroidHardwareBufferPropertiesANDROID");
            if(!get)return VK_ERROR_EXTENSION_NOT_PRESENT;
            VkAndroidHardwareBufferPropertiesANDROID props{VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_PROPERTIES_ANDROID};
            CHECK(get(dev,buffer,&props));
            if(!props.memoryTypeBits)return VK_ERROR_INVALID_EXTERNAL_HANDLE;
            VkExternalMemoryImageCreateInfo ex{VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO};
            ex.handleTypes=VK_EXTERNAL_MEMORY_HANDLE_TYPE_ANDROID_HARDWARE_BUFFER_BIT_ANDROID;
            im.pNext=&ex; im.extent={d.width,d.height,1};
            im.usage|=VK_IMAGE_USAGE_SAMPLED_BIT;
            CHECK(vkCreateImage(dev,&im,nullptr,&image));
            VkMemoryDedicatedAllocateInfo dedicated{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO};
            dedicated.image=image;
            VkImportAndroidHardwareBufferInfoANDROID importInfo{VK_STRUCTURE_TYPE_IMPORT_ANDROID_HARDWARE_BUFFER_INFO_ANDROID,&dedicated,buffer};
            alloc.pNext=&importInfo; alloc.allocationSize=props.allocationSize; alloc.memoryTypeIndex=__builtin_ctz(props.memoryTypeBits);
#else
            im.tiling=VK_IMAGE_TILING_LINEAR;
            CHECK(vkCreateImage(dev,&im,nullptr,&image));
            VkMemoryRequirements req;
            vkGetImageMemoryRequirements(dev,image,&req);
            VkPhysicalDeviceMemoryProperties mp;
            vkGetPhysicalDeviceMemoryProperties(gpu,&mp);
            u32 k=0;
            for(;k<mp.memoryTypeCount;k++)if((req.memoryTypeBits&(1u<<k)) &&
                (mp.memoryTypes[k].propertyFlags&VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT))break;
            if(k==mp.memoryTypeCount)return VK_ERROR_MEMORY_MAP_FAILED;
            alloc.memoryTypeIndex=k; alloc.allocationSize=req.size;
#endif
        }
        CHECK(vkAllocateMemory(dev,&alloc,nullptr,&mem));
        CHECK(vkBindImageMemory(dev,image,mem,0));
        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image=image; vi.viewType=VK_IMAGE_VIEW_TYPE_2D; vi.format=im.format;
        vi.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
        CHECK(vkCreateImageView(dev,&vi,nullptr,&view));
        if(auxBytes){
            aux.dev=dev;im.format=VkFormat(local->stride);
            CHECK(vkCreateImage(dev,&im,nullptr,&aux.image));
            VkMemoryRequirements req{};
            vkGetImageMemoryRequirements(dev,aux.image,&req);
            CHECK(aux.allocate(memoryTypes,req,0,&aux.pixels));
            CHECK(vkBindImageMemory(dev,aux.image,aux.pixels,0));
            vi.image=aux.image;vi.format=im.format;
            CHECK(vkCreateImageView(dev,&vi,nullptr,&aux.view));
            im.format=VkFormat(local->fmt);
        }
        VkAttachmentDescription att{};
        att.format=im.format; att.samples=im.samples; att.loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;
        att.storeOp=VK_ATTACHMENT_STORE_OP_STORE; att.stencilLoadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        att.stencilStoreOp=VK_ATTACHMENT_STORE_OP_DONT_CARE; att.finalLayout=VK_IMAGE_LAYOUT_GENERAL;
        VkAttachmentReference ref{0,VK_IMAGE_LAYOUT_GENERAL};
        VkSubpassDescription sub{};
        sub.colorAttachmentCount=1; sub.pColorAttachments=&ref;
        VkRenderPassCreateInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        sub.inputAttachmentCount=1;sub.pInputAttachments=&ref;
        VkSubpassDependency feedback{0,0,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
            VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
            VK_ACCESS_INPUT_ATTACHMENT_READ_BIT,VK_DEPENDENCY_BY_REGION_BIT};
        rp.dependencyCount=1;rp.pDependencies=&feedback;
        rp.attachmentCount=rp.subpassCount=1; rp.pAttachments=&att; rp.pSubpasses=&sub;
        if(auxBytes){
            VkAttachmentDescription attachments[]={att,att};
            attachments[1].format=VkFormat(local->stride);
            for(u32 i=0;i<2;i++){
                // A deterministic zero clear is permitted for DONT_CARE.
                attachments[i].loadOp=(route.loads()&(1u<<i))?VK_ATTACHMENT_LOAD_OP_LOAD:VK_ATTACHMENT_LOAD_OP_CLEAR;
                attachments[i].initialLayout=preload?VK_IMAGE_LAYOUT_GENERAL:VK_IMAGE_LAYOUT_UNDEFINED;
            }
            VkAttachmentReference colors[]={{route.first(),VK_IMAGE_LAYOUT_GENERAL},{1-route.first(),VK_IMAGE_LAYOUT_GENERAL}};
            VkAttachmentReference input{route.input()-1,VK_IMAGE_LAYOUT_GENERAL};
            sub.colorAttachmentCount=route.colors();sub.pColorAttachments=colors;
            sub.inputAttachmentCount=route.input()?1:0;sub.pInputAttachments=&input;
            rp.attachmentCount=2;rp.pAttachments=attachments;
            CHECK(vkCreateRenderPass(dev,&rp,nullptr,&pass));
        }else{
            CHECK(vkCreateRenderPass(dev,&rp,nullptr,&pass));
            att.initialLayout=VK_IMAGE_LAYOUT_GENERAL;
            CHECK(vkCreateRenderPass(dev,&rp,nullptr,&partialPass));
            att.loadOp=VK_ATTACHMENT_LOAD_OP_LOAD;
            CHECK(vkCreateRenderPass(dev,&rp,nullptr,&loadPass));
        }
        VkImageView views[]={view,aux.view};
        VkFramebufferCreateInfo fi{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,nullptr,0,pass,auxBytes?2u:1u,views,w,h,1};
        CHECK(vkCreateFramebuffer(dev,&fi,nullptr,&fb));
        CHECK(makePipeline());
        VkCommandPoolCreateInfo pc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,nullptr,0,family};
        CHECK(vkCreateCommandPool(dev,&pc,nullptr,&pool));
        VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,nullptr,pool,VK_COMMAND_BUFFER_LEVEL_PRIMARY,1};
        CHECK(vkAllocateCommandBuffers(dev,&ca,&cmd));
        VkFenceCreateInfo fc{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        return vkCreateFence(dev,&fc,nullptr,&fence);
    }
    VkResult upload(const Upload& u,u32 bytes){
        ShaderLayout spec;
        if(!spec.reflect(u,bytes))return VK_ERROR_FEATURE_NOT_PRESENT;
        if(auxBytes&&!route.input())for(u32 i=0;i<spec.count;i++)
            if(spec.slots[i].input)return VK_ERROR_FEATURE_NOT_PRESENT;
        // Submissions are synchronous. No outstanding command uses the old set.
        CHECK(vkResetCommandPool(dev,pool,0));
        u32 index=u.magic==ProgramMagic?u.height:0;
        // Build using the renderer's working slot. Restore slot zero even
        // when shader compilation or a memory allocation fails.
        PipelineState saved{};
        auto& current=slot(0);
        if(index){saved=current;current=slot(index);}
        current.releasePipeline(dev);
        auto result=buildProgram(u,spec);
        if(index){slot(index)=current;current=saved;}
        return result;
    }
    VkResult buildProgram(const Upload& u,const ShaderLayout& spec){
        if((spec.nonUniform&&!nonUniform)||(spec.runtime&&!runtime))return VK_ERROR_FEATURE_NOT_PRESENT;
        bool large=false;
        if(spec.length){
            u32 resources=spec.length+spec.count+spec.blocks;
            large=resources>ordinaryLimit;
            if((!dynamic&&!spec.nonUniform)||(large&&resources>updateLimit))return VK_ERROR_FEATURE_NOT_PRESENT;
        }
        if(u.magic==ProgramMagic){CHECK(loadGeometry(u));}
        if(spec.length){
            array=new(std::nothrow) Texture[spec.length]{};
            if(!array)return VK_ERROR_OUT_OF_HOST_MEMORY;
            auto src=u.data+(u.vsBytes+u.fsBytes+sizeof geometry+geometry.vertices+geometry.indices+
                geometry.imageBytes()-geometry.tableBytes())/4;
            for(u32 i=0;i<spec.length;i++){
                auto t=geometry.table[i];
                if(!t.w)continue;
                CHECK(array[i].init(dev,memoryTypes,u,i,geometry,src));
                src+=t.w*t.h;
            }
        }
        for(u32 i=0;i<spec.count;i++){
            if(spec.slots[i].input)textures[i].dev=dev;
            else CHECK(textures[i].init(dev,memoryTypes,u,i,geometry));
        }
        if(spec.sets){
            textures[0].dev=dev;
            CHECK(textures[0].descriptors(textures,spec,route.input()==2?aux.view:view,ranges,array,large));
        }
        return makePipeline(&u);
    }
    VkResult makePipeline(const Upload* u=nullptr){
        VkPipelineShaderStageCreateInfo stages[2]{};
        for(int i=0;i<2;i++){
            VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
            sm.pCode=i?fs:vs; sm.codeSize=i?sizeof(fs):sizeof(vs);
            if(u){
                sm.pCode=u->data+(i?u->vsBytes/4:0);
                sm.codeSize=i?u->fsBytes:u->vsBytes;
            }
            CHECK(vkCreateShaderModule(dev,&sm,nullptr,&shaders[i]));
            stages[i]={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,nullptr,0,
                i?VK_SHADER_STAGE_FRAGMENT_BIT:VK_SHADER_STAGE_VERTEX_BIT,shaders[i],"main"};
        }
        VkPushConstantRange range{VK_SHADER_STAGE_VERTEX_BIT|VK_SHADER_STAGE_FRAGMENT_BIT,0,128};
        VkPipelineLayoutCreateInfo lc{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        if(u){lc.setLayoutCount=textures[0].setCount;lc.pSetLayouts=textures[0].layouts;}
        lc.pushConstantRangeCount=1; lc.pPushConstantRanges=&range;
        CHECK(vkCreatePipelineLayout(dev,&lc,nullptr,&layout));
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology=geometry.topology?VkPrimitiveTopology(geometry.topology):VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkVertexInputBindingDescription bindings[MaxStreams]{};
        VkVertexInputAttributeDescription attrs[MaxAttributes]{};
        for(u32 b=0;b<MaxStreams;b++){
            auto s=geometry.streams[b];
            if(s.count)bindings[vi.vertexBindingDescriptionCount++]={b,s.stride,VkVertexInputRate(s.rate)};
        }
        for(u32 j=0;j<geometry.attributes;j++){
            auto a=geometry.attrs[j];
            VkFormatProperties props{};
            vkGetPhysicalDeviceFormatProperties(gpu,VkFormat(a.format),&props);
            if(!(props.bufferFeatures&VK_FORMAT_FEATURE_VERTEX_BUFFER_BIT))return VK_ERROR_FORMAT_NOT_SUPPORTED;
            attrs[j]={a.location,a.binding,VkFormat(a.format),a.offset};
        }
        vi.vertexAttributeDescriptionCount=geometry.attributes;
        vi.pVertexBindingDescriptions=bindings;vi.pVertexAttributeDescriptions=attrs;
        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount=vp.scissorCount=1;
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.lineWidth=1;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
        VkPipelineColorBlendAttachmentState blend{};
        rs.cullMode=geometry.cull;rs.frontFace=VkFrontFace(geometry.front);
        blend.colorWriteMask=geometry.topology?geometry.mask:15;
        if(geometry.blend){
            blend.blendEnable=VK_TRUE;
            blend.srcColorBlendFactor=VkBlendFactor(geometry.srcColor);
            blend.dstColorBlendFactor=VkBlendFactor(geometry.dstColor);
            blend.srcAlphaBlendFactor=VkBlendFactor(geometry.srcAlpha);
            blend.dstAlphaBlendFactor=VkBlendFactor(geometry.dstAlpha);
            blend.colorBlendOp=VkBlendOp(geometry.colorOp);
            blend.alphaBlendOp=VkBlendOp(geometry.alphaOp);
        }
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        if(u&&geometry.dual+1!=route.colors())return VK_ERROR_FEATURE_NOT_PRESENT;
        VkPipelineColorBlendAttachmentState statesByOutput[]={blend,blend};
        if(geometry.dual){
            auto& dst=statesByOutput[1];auto& src=geometry.second;
            dst={};dst.colorWriteMask=src.mask;dst.blendEnable=src.blend;
            dst.srcColorBlendFactor=VkBlendFactor(src.srcColor);dst.dstColorBlendFactor=VkBlendFactor(src.dstColor);
            dst.srcAlphaBlendFactor=VkBlendFactor(src.srcAlpha);dst.dstAlphaBlendFactor=VkBlendFactor(src.dstAlpha);
            dst.colorBlendOp=VkBlendOp(src.colorOp);dst.alphaBlendOp=VkBlendOp(src.alphaOp);
            if(!independent&&memcmp(&dst,&blend,sizeof blend))return VK_ERROR_FEATURE_NOT_PRESENT;
        }
        cb.attachmentCount=route.colors();cb.pAttachments=statesByOutput;
        memcpy(cb.blendConstants,geometry.constants,sizeof geometry.constants);
        VkDynamicState states[]={VK_DYNAMIC_STATE_VIEWPORT,VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,nullptr,0,2,states};
        VkGraphicsPipelineCreateInfo pi{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        pi.stageCount=2; pi.pStages=stages; pi.pVertexInputState=&vi; pi.pInputAssemblyState=&ia;
        pi.pViewportState=&vp; pi.pRasterizationState=&rs; pi.pMultisampleState=&ms;
        pi.pColorBlendState=&cb; pi.pDynamicState=&dy; pi.layout=layout; pi.renderPass=pass;
        return vkCreateGraphicsPipelines(dev,VK_NULL_HANDLE,1,&pi,nullptr,&pipeline);
    }
    VkResult replay(const Batch& b,u32 bytes){
        if(!valid(b,bytes,w,h))return VK_ERROR_FEATURE_NOT_PRESENT;
        if(b.ops[0].data[9]!=route.bits)return VK_ERROR_FEATURE_NOT_PRESENT;
        PipelineState* active=&slot(0);
        for(u32 i=0;i<b.count;i++){
            auto& op=b.ops[i];
            if(op.code==Bind)active=&slot(op.data[0]-1);
            if(!active->pipeline||!active->inBounds(op))return VK_ERROR_FEATURE_NOT_PRESENT;
        }
        active=&slot(0);
        CHECK(vkResetCommandPool(dev,pool,0));
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        CHECK(vkBeginCommandBuffer(cmd,&begin));
        if(localBytes){
            auto d=b.ops[0].data;
            if(preload!=bool(d[4]||d[7]||route.loads()))return VK_ERROR_FEATURE_NOT_PRESENT;
            if(preload)copyLocal(true);
        }
        VkRect2D area{{0,0},{w,h}};
        for(u32 j=0;j<MaxPrograms;j++){
            auto& state=slot(j);
            for(auto& t:state.textures)t.transfer(cmd);
            if(state.array)for(u32 i=0;i<state.geometry.tableCount;i++)state.array[i].transfer(cmd);
        }
        for(u32 i=0;i<b.count;i++){
            auto& op=b.ops[i]; auto d=op.data;
            if((op.code==Draw||op.code==DrawArrays||op.code==DrawIndexed)&&
               active->geometry.hasInput()){
                VkMemoryBarrier dependency{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
                dependency.srcAccessMask=VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
                dependency.dstAccessMask=VK_ACCESS_INPUT_ATTACHMENT_READ_BIT;
                vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,VK_DEPENDENCY_BY_REGION_BIT,1,&dependency,0,nullptr,0,nullptr);
            }
            switch(op.code){
            case Begin:{
                VkClearValue clear[2]{};
                memcpy(clear,d,16);memcpy(clear+1,d+10,16);
                VkRenderPassBeginInfo r{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
#ifdef __ANDROID__
                if(!localBytes&&(d[4]||d[7])){
                    VkImageMemoryBarrier acquire{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
                    acquire.oldLayout=acquire.newLayout=VK_IMAGE_LAYOUT_GENERAL;
                    acquire.srcQueueFamilyIndex=VK_QUEUE_FAMILY_FOREIGN_EXT;acquire.dstQueueFamilyIndex=family;
                    acquire.dstAccessMask=VK_ACCESS_COLOR_ATTACHMENT_READ_BIT|VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
                    acquire.image=image;acquire.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
                    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                        0,0,nullptr,0,nullptr,1,&acquire);
                }
#endif
                if(d[7])area={{int(d[5]),int(d[6])},{d[7],d[8]}};
                r.renderPass=auxBytes?pass:(d[4]?loadPass:(d[7]?partialPass:pass)); r.framebuffer=fb; r.renderArea=area;
                r.clearValueCount=auxBytes?2:1;r.pClearValues=clear;
                vkCmdBeginRenderPass(cmd,&r,VK_SUBPASS_CONTENTS_INLINE); break;
            }
            case Bind:
                active=&slot(d[0]-1);
                vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,active->pipeline);
                for(u32 b=0;b<MaxStreams;b++)if(active->geometry.streams[b].count){
                    VkDeviceSize offset=active->geometry.streams[b].base;
                    vkCmdBindVertexBuffers(cmd,b,1,&active->mesh,&offset);
                }
                if(active->geometry.indices)vkCmdBindIndexBuffer(cmd,active->mesh,active->geometry.vertices,VK_INDEX_TYPE_UINT32);
                if(active->textures[0].setCount)vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,active->layout,0,active->textures[0].setCount,active->textures[0].sets,0,nullptr);
                break;
            case ClearRect:{
                VkClearAttachment color{};color.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;color.colorAttachment=d[8];
                memcpy(&color.clearValue.color,d+4,16);
                VkClearRect rect{{{int(d[0]),int(d[1])},{d[2],d[3]}},0,1};
                vkCmdClearAttachments(cmd,1,&color,1,&rect);
                break;
            }
            case FloatViewport:{
                VkViewport vp{};
                static_assert(sizeof vp==6*sizeof(float));
                memcpy(&vp,d,sizeof vp);
                vkCmdSetViewport(cmd,0,1,&vp);break;
            }
            case Viewport:{
                VkViewport vp{float(d[0]),float(d[1]),float(d[2]),float(d[3]),0,1};
                vkCmdSetViewport(cmd,0,1,&vp);break;
            }
            case Scissor:{
                auto clip=[](u32 v,u32 lo,u32 size){return v<lo?lo:(v>lo+size?lo+size:v);};
                auto x=clip(d[0],area.offset.x,area.extent.width);
                auto y=clip(d[1],area.offset.y,area.extent.height);
                auto right=clip(d[0]+d[2],area.offset.x,area.extent.width);
                auto bottom=clip(d[1]+d[3],area.offset.y,area.extent.height);
                VkRect2D r{{int(x),int(y)},{right-x,bottom-y}};
                vkCmdSetScissor(cmd,0,1,&r);break;
            }
            case ProgramPushHigh:vkCmdPushConstants(cmd,active->layout,VK_SHADER_STAGE_VERTEX_BIT|VK_SHADER_STAGE_FRAGMENT_BIT,64,64,d);break;
            case ProgramPush:
            case Push:vkCmdPushConstants(cmd,active->layout,VK_SHADER_STAGE_VERTEX_BIT|VK_SHADER_STAGE_FRAGMENT_BIT,0,64,d);break;
            case DrawIndexed:vkCmdDrawIndexed(cmd,d[0],d[1],d[2],int32_t(d[4]),d[3]);break;
            case DrawArrays:case Draw:vkCmdDraw(cmd,d[0],d[1],d[2],d[3]);break;
            case End:vkCmdEndRenderPass(cmd);break;
            }
        }
        if(localBytes)copyLocal(false);
        else{
            VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            barrier.srcAccessMask=VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
            barrier.oldLayout=barrier.newLayout=VK_IMAGE_LAYOUT_GENERAL;
            barrier.image=image; barrier.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
#ifdef __ANDROID__
            barrier.srcQueueFamilyIndex=family; barrier.dstQueueFamilyIndex=VK_QUEUE_FAMILY_FOREIGN_EXT;
#else
            barrier.srcQueueFamilyIndex=barrier.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
            barrier.dstAccessMask=VK_ACCESS_HOST_READ_BIT;
#endif
            vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,VK_PIPELINE_STAGE_HOST_BIT,
                0,0,nullptr,0,nullptr,1,&barrier);
        }
        CHECK(vkEndCommandBuffer(cmd));
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.commandBufferCount=1; submit.pCommandBuffers=&cmd;
        CHECK(vkResetFences(dev,1,&fence));
        CHECK(vkQueueSubmit(queue,1,&submit,fence));
        return vkWaitForFences(dev,1,&fence,VK_TRUE,5000000000ull);
    }
};
#undef CHECK
static void serve(int s,Renderer& r){
    UploadStorage storage;
    if(!storage.data)return;
    auto& packet=*storage.data;
    for(;;){
        ssize_t n=recv(s,&packet,sizeof packet,MSG_TRUNC);
        if(n<0 && errno==EINTR)continue;
        if(n<=0)return;
        if(n==sizeof(BulkHeader)&&packet.magic==BulkMagic){
            BulkHeader header;
            memcpy(&header,&packet,sizeof header);
            if(header.size<20+sizeof(Geometry)||header.size>sizeof packet||
               !exchangePixels(s,(u8*)&packet,header.size,false)||packet.magic!=ProgramMagic)return;
            n=header.size;
        }
        int32_t status=VK_ERROR_FEATURE_NOT_PRESENT;
        bool batch=false;
        if(n>=4 && (packet.magic==TextureMagic||packet.magic==DualMagic||packet.magic==ProgramMagic))status=r.upload(packet,u32(n));
        else if(n>=16 && n<=ssize_t(sizeof(Batch))){
            batch=true;
            Batch b;
            memcpy(&b,&packet,n);
            status=r.replay(b,u32(n));
        }
        if(batch&&r.localBytes&&!status){
            VkMappedMemoryRange range{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,nullptr,r.scratchMemory,0,VK_WHOLE_SIZE};
            status=vkInvalidateMappedMemoryRanges(r.dev,1,&range);
        }
        if(send(s,&status,sizeof status,MSG_NOSIGNAL)!=sizeof status || status!=VK_SUCCESS)return;
        if(batch&&r.localBytes){
            if(exchangePixels(s,(u8*)r.pixels,r.localBytes,true)&&r.auxBytes)
                exchangePixels(s,r.auxPixels(),r.auxBytes,true);
            return;
        }
    }
}
}
extern "C" __attribute__((visibility("default"))) void malemony_caps(DMsg* msg){
    malevk::Renderer renderer;
    if(renderer.init(nullptr,1,1,true)!=VK_SUCCESS)return;
    msg->n=(renderer.dynamic?D_DYNAMIC:0)|(renderer.nonUniform?D_NONUNIFORM:0)|(renderer.runtime?D_RUNTIME:0)|(renderer.independent?D_INDEPENDENT_BLEND:0);
    msg->size=renderer.ordinaryLimit>renderer.updateLimit?renderer.ordinaryLimit:renderer.updateLimit;
}
extern "C" __attribute__((visibility("default"))) void malemony_render(int s,void* target,u32 w,u32 h){
    malevk::Renderer renderer;
    int32_t status=renderer.init(target,w,h);
    if(send(s,&status,sizeof status,MSG_NOSIGNAL)==sizeof status && !status)malevk::serve(s,renderer);
}
extern "C" __attribute__((visibility("default"))) void malemony_local(int s,const DMsg* msg){
    timeval timeout{10,0};
    setsockopt(s,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof timeout);
    setsockopt(s,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof timeout);
    malevk::Renderer renderer;
    int32_t status=renderer.init(nullptr,msg->w,msg->h,false,msg);
    if(send(s,&status,sizeof status,MSG_NOSIGNAL)!=sizeof status||status)return;
    if(renderer.preload){
        if(!malevk::exchangePixels(s,(u8*)renderer.pixels,renderer.localBytes,false))return;
        if(renderer.auxBytes&&!malevk::exchangePixels(s,renderer.auxPixels(),renderer.auxBytes,false))return;
        VkMappedMemoryRange range{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,nullptr,renderer.scratchMemory,0,VK_WHOLE_SIZE};
        if(vkFlushMappedMemoryRanges(renderer.dev,1,&range)!=VK_SUCCESS)return;
    }
    malevk::serve(s,renderer);
}
