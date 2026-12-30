#include "malevk.h"
#include <vulkan/vulkan.h>
#include <sys/socket.h>
#include <errno.h>
#ifdef __ANDROID__
#include <android/hardware_buffer.h>
#include <vulkan/vulkan_android.h>
#endif

#define CHECK(call) do { VkResult result=(call); if(result!=VK_SUCCESS)return result; } while(0)
#include "validate.h"
#include "texture.h"
namespace malevk {
static const u32 vs[]={
#include "flat.vert.inc"
};
static const u32 fs[]={
#include "flat.frag.inc"
};
struct Renderer {
    Texture textures[2]{};
    VkPhysicalDeviceMemoryProperties memoryTypes{};
    VkInstance instance{};
    VkDevice dev{};
    VkQueue queue{};
    u32 family=0,w=0,h=0;
    VkImage image{};
    VkDeviceMemory mem{};
    VkImageView view{};
    VkRenderPass pass{};
    VkFramebuffer fb{};
    VkShaderModule shaders[2]{};
    VkPipelineLayout layout{};
    VkPipeline pipeline{};
    VkCommandPool pool{};
    VkCommandBuffer cmd{};
    VkFence fence{};
    ~Renderer(){
        if(dev){
            vkDeviceWaitIdle(dev);
            vkDestroyFence(dev,fence,nullptr);
            vkDestroyCommandPool(dev,pool,nullptr);
            releasePipeline();

            vkDestroyFramebuffer(dev,fb,nullptr);
            vkDestroyRenderPass(dev,pass,nullptr);
            vkDestroyImageView(dev,view,nullptr);
            vkDestroyImage(dev,image,nullptr);
            vkFreeMemory(dev,mem,nullptr);
            vkDestroyDevice(dev,nullptr);
        }
        if(instance)vkDestroyInstance(instance,nullptr);
    }
    VkResult init(void* target,u32 width,u32 height){
        w=width; h=height;
        if(!w||!h||w>16384||h>16384)return VK_ERROR_FORMAT_NOT_SUPPORTED;
        VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
        app.apiVersion=VK_API_VERSION_1_1;
        VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
        ci.pApplicationInfo=&app;
        CHECK(vkCreateInstance(&ci,nullptr,&instance));
        VkPhysicalDevice devices[8],gpu{};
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
        dc.queueCreateInfoCount=1; dc.pQueueCreateInfos=&qi;
#ifdef __ANDROID__
        const char* ext[]={"VK_ANDROID_external_memory_android_hardware_buffer","VK_EXT_queue_family_foreign"};
        dc.enabledExtensionCount=2; dc.ppEnabledExtensionNames=ext;
#endif
        CHECK(vkCreateDevice(gpu,&dc,nullptr,&dev));
        vkGetDeviceQueue(dev,family,0,&queue);
        vkGetPhysicalDeviceMemoryProperties(gpu,&memoryTypes);
        VkImageCreateInfo im{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        im.imageType=VK_IMAGE_TYPE_2D; im.format=VK_FORMAT_R8G8B8A8_UNORM;
        im.extent={w,h,1}; im.arrayLayers=im.mipLevels=1;
        im.samples=VK_SAMPLE_COUNT_1_BIT; im.usage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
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
        CHECK(vkAllocateMemory(dev,&alloc,nullptr,&mem));
        CHECK(vkBindImageMemory(dev,image,mem,0));
        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image=image; vi.viewType=VK_IMAGE_VIEW_TYPE_2D; vi.format=im.format;
        vi.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
        CHECK(vkCreateImageView(dev,&vi,nullptr,&view));
        VkAttachmentDescription att{};
        att.format=im.format; att.samples=im.samples; att.loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;
        att.storeOp=VK_ATTACHMENT_STORE_OP_STORE; att.stencilLoadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        att.stencilStoreOp=VK_ATTACHMENT_STORE_OP_DONT_CARE; att.finalLayout=VK_IMAGE_LAYOUT_GENERAL;
        VkAttachmentReference ref{0,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sub{};
        sub.colorAttachmentCount=1; sub.pColorAttachments=&ref;
        VkRenderPassCreateInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        rp.attachmentCount=rp.subpassCount=1; rp.pAttachments=&att; rp.pSubpasses=&sub;
        CHECK(vkCreateRenderPass(dev,&rp,nullptr,&pass));
        VkFramebufferCreateInfo fi{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,nullptr,0,pass,1,&view,w,h,1};
        CHECK(vkCreateFramebuffer(dev,&fi,nullptr,&fb));
        CHECK(makePipeline());
        VkCommandPoolCreateInfo pc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,nullptr,0,family};
        CHECK(vkCreateCommandPool(dev,&pc,nullptr,&pool));
        VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,nullptr,pool,VK_COMMAND_BUFFER_LEVEL_PRIMARY,1};
        CHECK(vkAllocateCommandBuffers(dev,&ca,&cmd));
        VkFenceCreateInfo fc{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        return vkCreateFence(dev,&fc,nullptr,&fence);
    }
    void releasePipeline(){
        vkDestroyPipeline(dev,pipeline,nullptr); pipeline={};
        vkDestroyPipelineLayout(dev,layout,nullptr); layout={};
        for(auto& shader:shaders){vkDestroyShaderModule(dev,shader,nullptr);shader={};}
        for(auto& t:textures)t.release();
    }
    VkResult upload(const Upload& u,u32 bytes){
        ShaderLayout spec;
        if(!spec.reflect(u,bytes))return VK_ERROR_FEATURE_NOT_PRESENT;
        // Submissions are synchronous. No outstanding command uses the old set.
        CHECK(vkResetCommandPool(dev,pool,0));
        releasePipeline();
        for(u32 i=0;i<u.count();i++)CHECK(textures[i].init(dev,memoryTypes,u,i));
        CHECK(textures[0].descriptors(textures,spec));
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
        VkPushConstantRange range{VK_SHADER_STAGE_VERTEX_BIT|VK_SHADER_STAGE_FRAGMENT_BIT,0,sizeof(PushData)};
        VkPipelineLayoutCreateInfo lc{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        if(u){lc.setLayoutCount=textures[0].setCount;lc.pSetLayouts=textures[0].layouts;}
        lc.pushConstantRangeCount=1; lc.pPushConstantRanges=&range;
        CHECK(vkCreatePipelineLayout(dev,&lc,nullptr,&layout));
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        vp.viewportCount=vp.scissorCount=1;
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.lineWidth=1;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
        VkPipelineColorBlendAttachmentState blend{};
        blend.colorWriteMask=15;
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        cb.attachmentCount=1; cb.pAttachments=&blend;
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
        CHECK(vkResetCommandPool(dev,pool,0));
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        CHECK(vkBeginCommandBuffer(cmd,&begin));
        for(auto& t:textures)t.transfer(cmd);
        for(u32 i=0;i<b.count;i++){
            auto& op=b.ops[i]; auto d=op.data;
            switch(op.code){
            case Begin:{
                VkClearValue clear{};
                memcpy(&clear,d,16);
                VkRenderPassBeginInfo r{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
                r.renderPass=pass; r.framebuffer=fb; r.renderArea.extent={w,h};
                r.clearValueCount=1; r.pClearValues=&clear;
                vkCmdBeginRenderPass(cmd,&r,VK_SUBPASS_CONTENTS_INLINE); break;
            }
            case Bind:
                vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,pipeline);
                if(textures[0].setCount)vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,layout,0,textures[0].setCount,textures[0].sets,0,nullptr);
                break;
            case Viewport:{
                VkViewport vp{float(d[0]),float(d[1]),float(d[2]),float(d[3]),0,1};
                vkCmdSetViewport(cmd,0,1,&vp);break;
            }
            case Scissor:{
                VkRect2D r{{int(d[0]),int(d[1])},{d[2],d[3]}};
                vkCmdSetScissor(cmd,0,1,&r);break;
            }
            case Push:vkCmdPushConstants(cmd,layout,VK_SHADER_STAGE_VERTEX_BIT|VK_SHADER_STAGE_FRAGMENT_BIT,0,64,d);break;
            case Draw:vkCmdDraw(cmd,d[0],d[1],d[2],d[3]);break;
            case End:vkCmdEndRenderPass(cmd);break;
            }
        }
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
    Upload packet;
    for(;;){
        ssize_t n=recv(s,&packet,sizeof packet,MSG_TRUNC);
        if(n<0 && errno==EINTR)continue;
        if(n<=0)return;
        int32_t status=VK_ERROR_FEATURE_NOT_PRESENT;
        if(n>=4 && (packet.magic==TextureMagic||packet.magic==DualMagic))status=r.upload(packet,u32(n));
        else if(n>=16 && n<=ssize_t(sizeof(Batch))){
            Batch b;
            memcpy(&b,&packet,n);
            status=r.replay(b,u32(n));
        }
        if(send(s,&status,sizeof status,MSG_NOSIGNAL)!=sizeof status || status!=VK_SUCCESS)return;
    }
}
}
extern "C" __attribute__((visibility("default"))) void malemony_render(int s,void* target,u32 w,u32 h){
    malevk::Renderer renderer;
    int32_t status=renderer.init(target,w,h);
    if(send(s,&status,sizeof status,MSG_NOSIGNAL)==sizeof status && !status)malevk::serve(s,renderer);
}
