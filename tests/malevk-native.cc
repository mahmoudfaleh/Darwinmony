// Compile the actual guest against a local socketpair and a test native window.
#define SYSTEM_NEW
#define VK_USE_PLATFORM_OHOS
#include "link.h"
#include <cassert>
#include <thread>
static int endpoint;
static int localConnect(){return dup(endpoint);}
#define d_connect localConnect
#define vkGetDeviceProcAddr guestGetDeviceProcAddr
#include "../drivers/vulkan/malevk-guest.cc"
#undef vkGetDeviceProcAddr
#undef d_connect
#include "../native/malevk/render.cc"
#include "malevk-mesh.h"

int main(){
    using namespace wsi;
    Renderer host;
    assert(!host.init(nullptr,256,128));
    int target[2];assert(!pipe(target));
    Guest guestDevice;
    VkDevice d=VkDevice(&guestDevice);
    VkQueue q=VkQueue(&guestDevice.context.queue);
    VkSurfaceCreateInfoOHOS sci{VK_STRUCTURE_TYPE_SURFACE_CREATE_INFO_OHOS};
    sci.window=(OHNativeWindow*)target;
    VkSurfaceKHR s;
    assert(!surface(nullptr,&sci,nullptr,&s));
    VkSwapchainCreateInfoKHR ci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    ci.surface=s;ci.minImageCount=2;ci.imageFormat=VK_FORMAT_R8G8B8A8_UNORM;
    ci.imageExtent={256,128};ci.imageArrayLayers=1;
    ci.imageUsage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    ci.preTransform=VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    ci.compositeAlpha=VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;ci.presentMode=VK_PRESENT_MODE_FIFO_KHR;
    VkSwapchainKHR chain;
    assert(!wsi::create(d,&ci,nullptr,&chain));
    VkImage imgs[2];u32 count=2;
    assert(!images(d,chain,&count,imgs));
    BufferHandle handle{};handle.fd=target[0];handle.width=256;handle.height=128;handle.format=12;
    NativeInfo nb{VkStructureType(1000453001),nullptr,&handle};
    VkImageCreateInfo im{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,&nb};
    im.imageType=VK_IMAGE_TYPE_2D;im.extent={256,128,1};im.format=ci.imageFormat;
    im.arrayLayers=im.mipLevels=1;im.samples=VK_SAMPLE_COUNT_1_BIT;im.usage=ci.imageUsage;
    VkImage imported;
    assert(!createImage(d,&im,nullptr,&imported));
    MeshTest mesh(d,VkRenderPass(1),guestGetDeviceProcAddr);
    VkDescriptorSetLayoutBinding binding{7,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_FRAGMENT_BIT,nullptr};
    VkDescriptorSetLayoutCreateInfo lci{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,nullptr,0,1,&binding};
    VkDescriptorSetLayout sl;
    assert(!setLayout(d,&lci,nullptr,&sl));
    MeshTest sampled(d,VkRenderPass(1),guestGetDeviceProcAddr,sl);
    VkDescriptorPoolSize size{binding.descriptorType,1};
    VkDescriptorPoolCreateInfo pci{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,nullptr,1,1,1,&size};
    VkDescriptorPool pool;
    assert(!descriptorPool(d,&pci,nullptr,&pool));
    VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,nullptr,pool,1,&sl};
    VkDescriptorSet set,extra;
    assert(!allocateSets(d,&ai,&set));
    assert(allocateSets(d,&ai,&extra)==VK_ERROR_OUT_OF_POOL_MEMORY);
    dropSetLayout(d,sl,nullptr);
    im.pNext=nullptr;im.extent={1,1,1};im.tiling=VK_IMAGE_TILING_LINEAR;
    im.usage=VK_IMAGE_USAGE_SAMPLED_BIT;im.initialLayout=VK_IMAGE_LAYOUT_PREINITIALIZED;
    VkImage texture;
    assert(!createImage(d,&im,nullptr,&texture));
    VkMemoryAllocateInfo ma{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,nullptr,4,0};
    VkDeviceMemory memory;void* texel;
    assert(!allocate(d,&ma,nullptr,&memory)&&!bindImage(d,texture,memory,0));
    assert(!map(d,memory,0,4,0,&texel));memcpy(texel,"\0\0\xff\xff",4);unmap(d,memory);
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vi.image=texture;vi.viewType=VK_IMAGE_VIEW_TYPE_2D;vi.format=im.format;
    vi.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
    VkDescriptorImageInfo di{};
    assert(!view(d,&vi,nullptr,&di.imageView));
    VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    si.addressModeU=si.addressModeV=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    assert(!sampler(d,&si,nullptr,&di.sampler));
    di.imageLayout=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,nullptr,set,7,0,1,binding.descriptorType,&di};
    updateSets(d,1,&write,0,nullptr);
    for(int frame=0;frame<5;frame++){
        int pair[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET,0,pair));endpoint=pair[0];
        std::thread worker([&]{
            DMsg msg{};int fd=-1;
            assert(d_recv(pair[1],msg,&fd)&&msg.type==D_MALEMONY_GPU&&fd>=0);
            struct stat a,b;
            assert(!fstat(fd,&a)&&!fstat(target[0],&b)&&a.st_ino==b.st_ino);
            close(fd);
            int ok=0;assert(send(pair[1],&ok,4,0)==4);
            serve(pair[1],host);
        });
        u32 idx;
        if(frame<2)assert(!acquire(d,chain,UINT64_MAX,nullptr,nullptr,&idx));
        else assert(!acquireNative(d,imported,-1,nullptr,nullptr));
        Command c;
        auto cmd=VkCommandBuffer(&c);
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        assert(!Context::begin(cmd,&bi));
        VkClearValue clear{};clear.color.float32[frame%4]=1;clear.color.float32[3]=1;
        VkRenderPassBeginInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        rp.renderPass=VkRenderPass(1);rp.framebuffer=VkFramebuffer(frame<2?imgs[idx]:imported);
        rp.renderArea.extent=ci.imageExtent;rp.clearValueCount=1;rp.pClearValues=&clear;
        beginPass(cmd,&rp,VK_SUBPASS_CONTENTS_INLINE);
        if(frame>=3)mesh.draw(cmd);
        if(frame==4){
            bindSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,sampled.layout,0,1,&set,0,nullptr);
            sampled.draw(cmd,true);
        }
        Context::endPass(cmd);assert(!Context::end(cmd));
        VkSubmitInfo batch{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        batch.commandBufferCount=1;batch.pCommandBuffers=&cmd;
        assert(!submit(q,1,&batch,nullptr));
        close(endpoint);worker.join();close(pair[1]);
        if(frame==3){
            auto bad=c.ctx.recorder.b;
            auto& op=bad.ops[bad.count-2];
            assert(op.code==DrawIndexed);
            op.data[2]=99;
            assert(host.replay(bad,bad.bytes())==VK_ERROR_FEATURE_NOT_PRESENT);
            op.data[2]=0; // first index is 7, outside this vertex buffer
            assert(host.replay(bad,bad.bytes())==VK_ERROR_FEATURE_NOT_PRESENT);
            op.data[1]=~0u;
            assert(!valid(bad,bad.bytes(),256,128));
        }
        if(frame<2){
            VkPresentInfoKHR info{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,nullptr,0,nullptr,1,&chain,&idx};
            assert(!present(q,&info));
        }else{
            int fd=0;assert(!releaseNative(q,0,nullptr,imported,&fd)&&fd==-1);
        }
        VkImageSubresource sub{VK_IMAGE_ASPECT_COLOR_BIT,0,0};
        VkSubresourceLayout layout;
        vkGetImageSubresourceLayout(host.dev,host.image,&sub,&layout);
        void* ptr;
        assert(!vkMapMemory(host.dev,host.mem,0,VK_WHOLE_SIZE,0,&ptr));
        VkMappedMemoryRange range{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,nullptr,host.mem,0,VK_WHOLE_SIZE};
        assert(!vkInvalidateMappedMemoryRanges(host.dev,1,&range));
        auto px=(u8*)ptr+layout.offset+layout.rowPitch*64+128*4;
        if(frame==4){
            assert(!memcmp(px-64*4,"\0\xff\0\xff",4));
            assert(!memcmp(px+64*4,"\0\0\xff\xff",4));
            puts("Two pipelines, sampled descriptor binding 7 and split frame passed");
        }else for(int j=0;j<4;j++)assert(px[j]==(j==(frame==3?1:frame)||j==3?255:0));
        vkUnmapMemory(host.dev,host.mem);
    }
    assert(!freeSets(d,pool,1,&set));
    dropDescriptorPool(d,pool,nullptr);dropSampler(d,di.sampler,nullptr);
    destroyView(d,di.imageView,nullptr);destroyImage(d,texture,nullptr);drop(d,memory,nullptr);
    destroyImage(d,imported,nullptr);
    u32 idx;assert(!acquire(d,chain,UINT64_MAX,nullptr,nullptr,&idx));
    wsi::destroy(d,chain,nullptr); // abort an outstanding buffer
    destroySurface(nullptr,s,nullptr);
    close(target[0]);close(target[1]);
    puts("Mock OHOS window and native-buffer paths: FD transfer and real Vulkan RGB readback, indexed and instanced strip passed");
}
