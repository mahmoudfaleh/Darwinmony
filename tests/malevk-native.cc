// Compile the actual guest against a local socketpair and a test native window.
#define SYSTEM_NEW
#define VK_USE_PLATFORM_OHOS
#include "link.h"
#include <cassert>
#include <initializer_list>
#include <thread>
static int endpoint;
static int connections[3],pending=0;
static int localConnect(){return pending?connections[--pending]:dup(endpoint);}
#define d_connect localConnect
#define vkGetDeviceProcAddr guestGetDeviceProcAddr
#include "../drivers/vulkan/malevk-guest.cc"
#undef vkGetDeviceProcAddr
#undef d_connect
#include "../native/malevk/render.cc"
#include "malevk-mesh.h"
#include "../drivers/helpers/malevk-frame.h"

static int nativeRefs=0;
extern "C" BufferHandle* OH_NativeBuffer_GetBufferHandle(const OH_NativeBuffer* p){return (BufferHandle*)p;}
extern "C" int OH_NativeBuffer_Reference(OH_NativeBuffer*){nativeRefs++;return 0;}
extern "C" int OH_NativeBuffer_Unreference(OH_NativeBuffer*){nativeRefs--;return 0;}
#include "malevk-semaphore.h"
int main(){
    using namespace wsi;
    // A query must clear unsupported feature bits even with a private node
    // in the middle. Passing the result back must not enable those features.
    discovery::Physical gpu{};
    VkPhysicalDevice phys=VkPhysicalDevice(&gpu);
    VkPhysicalDeviceSamplerYcbcrConversionFeatures yuv{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SAMPLER_YCBCR_CONVERSION_FEATURES,nullptr,1};
    VkBaseOutStructure hint{VkStructureType(0x7fffffda),(VkBaseOutStructure*)&yuv};
    VkPhysicalDeviceDescriptorIndexingFeatures indexing{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES,&hint};
    indexing.runtimeDescriptorArray=indexing.shaderInputAttachmentArrayDynamicIndexing=1;
    VkPhysicalDeviceFeatures2 query{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,&indexing};
    discovery::features2(phys,&query);
    assert(!indexing.runtimeDescriptorArray&&!indexing.shaderInputAttachmentArrayDynamicIndexing&&!yuv.samplerYcbcrConversion);
    assert(indexing.pNext==&hint&&hint.pNext==(VkBaseOutStructure*)&yuv);
    float priority=1;
    VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,nullptr,0,0,1,&priority};
    VkDeviceCreateInfo dc{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,&query,0x80000000u,1,&qi};
    VkDevice created{};
    yuv.samplerYcbcrConversion=1;
    assert(discovery::createDevice(phys,&dc,nullptr,&created)==VK_ERROR_FEATURE_NOT_PRESENT);
    yuv.samplerYcbcrConversion=0;
    indexing.runtimeDescriptorArray=1;
    assert(discovery::createDevice(phys,&dc,nullptr,&created)==VK_ERROR_FEATURE_NOT_PRESENT);
    int capsPair[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET,0,capsPair));
    DMsg capsReply{};capsReply.type=D_MALEMONY_CAPS;
    malemony_caps(&capsReply);
    assert(d_send(capsPair[1],capsReply,D_HEAD,nullptr,0));
    discovery::queryCaps(gpu,capsPair[0]);
    DMsg request{};assert(d_recv(capsPair[1],request,nullptr)&&request.type==D_MALEMONY_CAPS);
    close(capsPair[1]);
    discovery::features2(phys,&query);
    assert(query.features.shaderSampledImageArrayDynamicIndexing&&indexing.runtimeDescriptorArray&&
           indexing.shaderSampledImageArrayNonUniformIndexing&&gpu.limit==512);
    puts("Host capability query and guest indexing feature negotiation passed");
    assert(!discovery::createDevice(phys,&dc,nullptr,&created));
    VkDeviceQueueInfo2 queueInfo{VK_STRUCTURE_TYPE_DEVICE_QUEUE_INFO_2};
    VkQueue checkQueue{};
    getQueue2(created,&queueInfo,&checkQueue);
    assert(checkQueue==VkQueue(&guest(created)->context.queue));
    VkPhysicalDeviceMaintenance3Properties limits{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_3_PROPERTIES};
    VkPhysicalDeviceProperties2 props2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2,&limits};
    discovery::properties2(phys,&props2);
    assert(limits.maxPerSetDescriptors==MaxBindings+TableLimit-1&&limits.maxMemoryAllocationSize==BlockBytes);
    assert(props2.properties.limits.maxVertexOutputComponents==64);
    assert(props2.properties.limits.maxFragmentInputComponents==64);
    assert(props2.properties.limits.maxUniformBufferRange==UniformBytes);
    assert(props2.properties.limits.maxStorageBufferRange==StorageBytes);
    assert(props2.properties.limits.maxPushConstantsSize==128);
    VkDescriptorSetLayoutSupport supportInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_SUPPORT};
    VkDescriptorSetLayoutBinding one{0,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_FRAGMENT_BIT};
    VkDescriptorSetLayoutCreateInfo layoutInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,nullptr,0,1,&one};
    auto supports=(PFN_vkGetDescriptorSetLayoutSupportKHR)guestGetDeviceProcAddr(created,"vkGetDescriptorSetLayoutSupportKHR");
    assert(supports);
    supports(created,&layoutInfo,&supportInfo);
    assert(supportInfo.supported);
    one.descriptorCount=TableLimit+1;
    supports(created,&layoutInfo,&supportInfo);
    assert(!supportInfo.supported);
    {
        VkPhysicalDeviceMemoryProperties mem{};
        discovery::memory(phys,&mem);
        assert(mem.memoryHeaps[0].flags&VK_MEMORY_HEAP_DEVICE_LOCAL_BIT);
        assert(mem.memoryHeaps[0].size==HeapBytes);
        assert((mem.memoryTypes[0].propertyFlags&10)==10);
        VkBufferCreateInfo copyInfo{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        copyInfo.size=215296;copyInfo.usage=VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        VkBuffer copyBuffer25{};
        assert(!createBuffer(created,&copyInfo,nullptr,&copyBuffer25));
        VkMemoryAllocateInfo readbackInfo{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,nullptr,215296,0};
        VkDeviceMemory readbackMemory{};
        assert(!allocate(created,&readbackInfo,nullptr,&readbackMemory));
        assert(!bindMemory(created,copyBuffer25,readbackMemory,0));
        destroyBuffer(created,copyBuffer25,nullptr);drop(created,readbackMemory,nullptr);
        VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,nullptr,BlockBytes+1,0};
        VkDeviceMemory blocks[HeapSlots]{};
        assert(allocate(created,&alloc,nullptr,blocks)==VK_ERROR_OUT_OF_DEVICE_MEMORY);
        alloc.allocationSize=256;
        for(auto& block:blocks)assert(!allocate(created,&alloc,nullptr,&block));
        VkBufferCreateInfo buf{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        buf.size=64;buf.usage=VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        VkBuffer handle{};
        assert(!createBuffer(created,&buf,nullptr,&handle));
        VkMemoryRequirements req{};
        bufferRequirements(created,handle,&req);
        assert(req.alignment==16);
        assert(bindMemory(created,handle,blocks[0],4)==VK_ERROR_INITIALIZATION_FAILED);
        assert(!bindMemory(created,handle,blocks[0],16));
        destroyBuffer(created,handle,nullptr);
        for(auto block:blocks)drop(created,block,nullptr);
        assert(!guest(created)->used);
        puts("Guest heap allocation limits, alignment and reclamation passed");
    }
    destroyDevice(created,nullptr);
    Renderer host;
    assert(!host.init(nullptr,256,128));
    int target[2]={memfd_create("native-buffer",0),-1};
    assert(target[0]>=0&&!ftruncate(target[0],256*128*4));
    Guest guestDevice;
    assert((void*)&guestDevice==(void*)&guestDevice.context.loaderDispatch);
    VkDevice d=VkDevice(&guestDevice);
    // Match recorded sizes using valid synthetic modules, without guest code.
    for(u32 length:{21692u,23376u}){
        u32 code[MaxShaderWords]{};
        u32 words=sizeof(meshVertex)/4;
        assert(meshVertex[words-2]==0x100fd&&meshVertex[words-1]==0x10038);
        memcpy(code,meshVertex,sizeof(meshVertex)-8);
        for(u32 i=words-2;i<length/4-2;i++)code[i]=0x10000; // OpNop
        memcpy(code+length/4-2,meshVertex+words-2,8);
        VkShaderModuleCreateInfo moduleInfo{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        moduleInfo.pCode=code;moduleInfo.codeSize=length;
        VkShaderModule module{};
        assert(!shader(d,&moduleInfo,nullptr,&module));
        ShaderLayout check{};
        check.inputs[0]=12;
        assert(check.stage(code,length/4,false));
        destroyShader(d,module,nullptr);
    }
    VkDescriptorSetLayoutBinding filter[58]{};
    for(u32 j=0;j<58;j++)filter[j]={j,VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,1,(j==0||j==9)?17u:16u,nullptr};
    VkDescriptorSetLayoutCreateInfo filterInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,nullptr,0,58,filter};
    VkDescriptorSetLayout filterLayout;
    assert(!setLayout(d,&filterInfo,nullptr,&filterLayout));
    {
        Program program{};
        program.layout.count=1;
        program.layout.sets[0]=*(SetLayout*)filterLayout;
        u32 words[sizeof(sampledFragment)/4];
        memcpy(words,sampledFragment,sizeof words);
        for(u32 j=5;j<sizeof(words)/4;j+=words[j]>>16)
            if((words[j]&65535)==71&&words[j+2]==33)words[j+3]=57;
        program.layout.sets[0].types[57]=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        Slot module{0,sizeof words,words};
        assert(program.descriptors(module,16)&&program.used[0]==(1ull<<57));
        Geometry g{};
        g.attributes=2;g.vertices=24;
        g.attrs[0]={0,0,VK_FORMAT_R32_UINT,0};
        g.attrs[1]={1,2,VK_FORMAT_R32G32_SFLOAT,0};
        g.streams[0]={4,0,0,2};g.streams[2]={8,1,8,2};
        assert(g.validStreams(false));
        g.streams[2].count=~0u;
        assert(!g.validStreams(false));
        g.streams[2].count=2;g.streams[2].base=4;
        assert(!g.validStreams(false));
        g.streams[2].base=8;g.attrs[1].location=0;
        assert(!g.validStreams(false));
        VkDescriptorPoolSize sizes[]={{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,58},{VK_DESCRIPTOR_TYPE_SAMPLER,1}};
        VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,nullptr,0,1024,2,sizes};
        VkDescriptorPool pool;
        assert(!descriptorPool(d,&pi,nullptr,&pool));
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,nullptr,pool,1,&filterLayout};
        VkDescriptorSet set;
        assert(!allocateSets(d,&ai,&set)&&((Set*)set)->layout.find(57)==57);
        assert(!resetSets(d,pool,0)&&!allocateSets(d,&ai,&set));
        dropDescriptorPool(d,pool,nullptr);
    }
    VkPushConstantRange extended{17,0,128};
    VkPipelineLayoutCreateInfo filterPipeline{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,nullptr,0,1,&filterLayout,1,&extended};
    VkPipelineLayout filterHandle;
    assert(!wsi::layout(d,&filterPipeline,nullptr,&filterHandle));
    destroyLayout(d,filterHandle,nullptr);dropSetLayout(d,filterLayout,nullptr);
    assert(vertexType(VK_FORMAT_R32_UINT).kind==30);
    assert(vertexType(VK_FORMAT_R16G16_SFLOAT).kind==12);
    assert(vertexType(VK_FORMAT_R8G8B8A8_UNORM).kind==14);
    assert(!vertexType(VK_FORMAT_D32_SFLOAT).bytes);
    puts("V24 shader lengths, 58 uniform bindings, 128 byte push range and cached readback passed");
    testSemaphore(d);
    VkQueue q=VkQueue(&guestDevice.context.queue);
    {
        int sockets[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET,0,sockets));
        connections[0]=sockets[0];pending=1;
        std::thread server([&]{
            DMsg msg{};assert(d_recv(sockets[1],msg,nullptr)&&msg.type==D_MALEMONY_LOCAL);
            malemony_local(sockets[1],&msg);close(sockets[1]);
        });
        assert(!check_frame(guestGetDeviceProcAddr,d,q)&&!pending);
        server.join();
        puts("Launcher DDGR screen damage pass and Vulkan pixel readback passed");
    }
    testTimeline(d,q);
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
    // MatePad DDGR log: 232x232, format 37, mipLevels 1, usage 151.
    auto local=im;local.pNext=nullptr;local.extent={232,232,1};local.usage=151;
    VkImageFormatProperties caps{};
    assert(!discovery::image({},local.format,local.imageType,local.tiling,local.usage,0,&caps));
    assert(caps.maxExtent.width>=232);
    VkImage scratch;
    assert(!createImage(d,&local,nullptr,&scratch));
    VkMemoryRequirements need{};
    requirements(d,scratch,&need);
    assert(need.size==232*232*4);
    VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,nullptr,need.size,0};
    VkDeviceMemory backing;
    assert(!allocate(d,&alloc,nullptr,&backing)&&!bindImage(d,scratch,backing,0));
    {
        auto copy=(PFN_vkCmdCopyImage)guestGetDeviceProcAddr(d,"vkCmdCopyImage");
        assert(copy);
        Command cmd{};cmd.device=d;
        auto cb=VkCommandBuffer(&cmd);
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        assert(!wsi::begin(cb,&bi));
        Target headless{};headless.w=headless.h=232;headless.acquired=true;
        VkClearValue clear{};
        VkRenderPassBeginInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        rp.renderPass=VkRenderPass(1);rp.framebuffer=VkFramebuffer(&headless);
        rp.renderArea.extent={232,232};rp.clearValueCount=1;rp.pClearValues=&clear;
        beginPass(cb,&rp,VK_SUBPASS_CONTENTS_INLINE);
        cmd.ctx.recorder.viewport({0.25f,232,232,-232,0.2f,0.8f});
        Context::endPass(cb);
        VkImageSubresourceLayers layer{VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
        VkImageCopy rect{layer,{1,2,0},layer,{10,11,0},{2,2,1}};
        copy(cb,scratch,VK_IMAGE_LAYOUT_GENERAL,scratch,VK_IMAGE_LAYOUT_GENERAL,1,&rect);
        assert(!endCommand(cb)&&cmd.saved==1);
        auto bad=cmd.first->recorder.b;bad.ops[1].data[1]=0x7fc00000;
        assert(!valid(bad,bad.bytes(),232,232));
        void* data=nullptr;assert(!map(d,backing,0,need.size,0,&data));
        auto words=(u32*)data;
        words[2*232+1]=123;words[3*232+2]=456;
        VkSubmitInfo batch{VK_STRUCTURE_TYPE_SUBMIT_INFO};batch.commandBufferCount=1;batch.pCommandBuffers=&cb;
        assert(!submit(q,1,&batch,nullptr));
        assert(words[11*232+10]==123&&words[12*232+11]==456&&!words[11*232+9]);
        unmap(d,backing);
        assert(!wsi::begin(cb,&bi));
        rect.srcOffset.x=-1;
        copy(cb,scratch,VK_IMAGE_LAYOUT_GENERAL,scratch,VK_IMAGE_LAYOUT_GENERAL,1,&rect);
        assert(endCommand(cb)==VK_ERROR_FEATURE_NOT_PRESENT);
        auto transient=local;transient.usage=208;transient.extent={512,512,1};
        VkImage temp{};
        assert(!createImage(d,&transient,nullptr,&temp));
        destroyImage(d,temp,nullptr);
        transient.usage|=VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        assert(createImage(d,&transient,nullptr,&temp)==VK_ERROR_FORMAT_NOT_SUPPORTED);
        puts("V26 CopyImage dispatch, pass ordering, bounds and 512x512 transient image passed");
    }
    destroyImage(d,scratch,nullptr);
    ((PFN_vkFreeMemory)guestGetDeviceProcAddr(d,"vkFreeMemory"))(d,backing,nullptr);
    local.usage|=VK_IMAGE_USAGE_STORAGE_BIT;
    assert(createImage(d,&local,nullptr,&scratch)==VK_ERROR_FORMAT_NOT_SUPPORTED);
    im.usage=151;
    VkPhysicalDeviceExternalImageFormatInfo oh{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_IMAGE_FORMAT_INFO,nullptr,
        VK_EXTERNAL_MEMORY_HANDLE_TYPE_OH_NATIVE_BUFFER_BIT_OHOS};
    VkPhysicalDeviceImageFormatInfo2 rgbaQuery{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2,&oh,
        im.format,im.imageType,im.tiling,im.usage,0};
    VkExternalImageFormatProperties externalCaps{VK_STRUCTURE_TYPE_EXTERNAL_IMAGE_FORMAT_PROPERTIES};
    VkImageFormatProperties2 answer{VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2,&externalCaps};
    assert(!discovery::image2({},&rgbaQuery,&answer));
    assert(externalCaps.externalMemoryProperties.externalMemoryFeatures&VK_EXTERNAL_MEMORY_FEATURE_IMPORTABLE_BIT);
    VkImage imported;
    assert(!createImage(d,&im,nullptr,&imported));
    handle.stride=256*4;handle.size=handle.stride*128;
    auto native=(OH_NativeBuffer*)&handle;
    VkNativeBufferFormatPropertiesOHOS fmt{VK_STRUCTURE_TYPE_NATIVE_BUFFER_FORMAT_PROPERTIES_OHOS};
    VkNativeBufferPropertiesOHOS props{VK_STRUCTURE_TYPE_NATIVE_BUFFER_PROPERTIES_OHOS,&fmt};
    assert(!nativeProperties(d,native,&props)&&props.memoryTypeBits==1&&props.allocationSize==256*128*4);
    assert(fmt.format==VK_FORMAT_R8G8B8A8_UNORM);
    VkExternalMemoryImageCreateInfo ex{VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO,nullptr,
        VK_EXTERNAL_MEMORY_HANDLE_TYPE_OH_NATIVE_BUFFER_BIT_OHOS};
    im.pNext=&ex;
    VkImage ext;
    assert(!createImage(d,&im,nullptr,&ext));
    VkMemoryDedicatedAllocateInfo dedicated{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO,nullptr,ext};
    VkImportNativeBufferInfoOHOS importInfo{VK_STRUCTURE_TYPE_IMPORT_NATIVE_BUFFER_INFO_OHOS,&dedicated,native};
    VkMemoryAllocateInfo externalAlloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,&importInfo,props.allocationSize,0};
    VkDeviceMemory extMemory;
    handle.stride=1;
    assert(allocate(d,&externalAlloc,nullptr,&extMemory)==VK_ERROR_INVALID_EXTERNAL_HANDLE&&!nativeRefs);
    handle.stride=256*4;
    assert(!allocate(d,&externalAlloc,nullptr,&extMemory)&&nativeRefs==1);
    assert(bindImage(d,ext,extMemory,4)==VK_ERROR_INVALID_EXTERNAL_HANDLE);
    VkMemoryDedicatedRequirements flags{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS};
    VkMemoryRequirements2 req2{VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2,&flags};
    VkImageMemoryRequirementsInfo2 input{VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2,nullptr,ext};
    imageRequirements2(d,&input,&req2);
    assert(flags.requiresDedicatedAllocation&&req2.memoryRequirements.size==props.allocationSize);
    VkBindImageMemoryInfo imageBinding{VK_STRUCTURE_TYPE_BIND_IMAGE_MEMORY_INFO,nullptr,ext,extMemory,0};
    assert(!bindImages2(d,1,&imageBinding));
    OH_NativeBuffer* exported=nullptr;
    VkMemoryGetNativeBufferInfoOHOS exportInfo{VK_STRUCTURE_TYPE_MEMORY_GET_NATIVE_BUFFER_INFO_OHOS,nullptr,extMemory};
    assert(!nativeExport(d,&exportInfo,&exported)&&exported==native&&nativeRefs==2);
    OH_NativeBuffer_Unreference(exported);
    // Sample a padded BGRA buffer through the same descriptor path as DDGR.
    BufferHandle src{};
    src.fd=memfd_create("sample",0);src.width=288;src.height=288;src.format=20;
    src.stride=1280;src.size=src.stride*src.height;
    assert(src.fd>=0&&!ftruncate(src.fd,src.size));
    unsigned row[320]{};
    for(int x=0;x<288;x++)row[x]=0xff0000ff;
    for(int y=0;y<288;y++)assert(pwrite(src.fd,row,sizeof row,y*src.stride)==sizeof row);
    auto sampleInfo=im;sampleInfo.extent={288,288,1};sampleInfo.usage=7;
    sampleInfo.format=VK_FORMAT_B8G8R8A8_UNORM;
    VkImage sampleImage;
    assert(!createImage(d,&sampleInfo,nullptr,&sampleImage));
    auto source=(OH_NativeBuffer*)&src;
    assert(!nativeProperties(d,source,&props)&&fmt.format==sampleInfo.format);
    VkMemoryDedicatedAllocateInfo dedic{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO,nullptr,sampleImage};
    VkImportNativeBufferInfoOHOS importedSource{VK_STRUCTURE_TYPE_IMPORT_NATIVE_BUFFER_INFO_OHOS,&dedic,source};
    VkMemoryAllocateInfo sourceAlloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,&importedSource,props.allocationSize,0};
    VkDeviceMemory sampleMemory;
    assert(!allocate(d,&sourceAlloc,nullptr,&sampleMemory));
    assert(!bindImage(d,sampleImage,sampleMemory,0));
    {
        Command cmd{};cmd.device=d;
        auto cb=VkCommandBuffer(&cmd);
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        assert(!wsi::begin(cb,&bi));
        VkImageSubresourceLayers layer{VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
        VkImageCopy rect{layer,{1,2,0},layer,{10,11,0},{2,2,1}};
        copyImage(cb,sampleImage,VK_IMAGE_LAYOUT_GENERAL,ext,VK_IMAGE_LAYOUT_GENERAL,1,&rect);
        rect.srcOffset={10,11,0};rect.dstOffset={2,3,0};
        copyImage(cb,ext,VK_IMAGE_LAYOUT_GENERAL,ext,VK_IMAGE_LAYOUT_GENERAL,1,&rect);
        VkSubmitInfo batch{VK_STRUCTURE_TYPE_SUBMIT_INFO};batch.commandBufferCount=1;batch.pCommandBuffers=&cb;
        assert(!endCommand(cb)&&!submit(q,1,&batch,nullptr));
        u32 pixel=0;
        assert(pread(handle.fd,&pixel,4,4*handle.stride+3*4)==4&&pixel==row[0]);
        puts("Padded BGRA to native RGBA and native readback passed");
    }
    // V21 trace: format 24, 1260x2844, stride 1280, size 5460480.
    BufferHandle nvHandle{};
    nvHandle.fd=memfd_create("nv12",0);nvHandle.width=1260;nvHandle.height=2844;nvHandle.format=24;
    nvHandle.stride=1280;nvHandle.size=5460480;
    assert(nvHandle.fd>=0&&!ftruncate(nvHandle.fd,nvHandle.size));
    auto yuvBuffer=(OH_NativeBuffer*)&nvHandle;
    --nvHandle.size;
    assert(nativeProperties(d,yuvBuffer,&props)==VK_ERROR_INVALID_EXTERNAL_HANDLE);
    ++nvHandle.size;
    assert(!nativeProperties(d,yuvBuffer,&props)&&fmt.formatFeatures==VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT);
    auto yuvInfo=sampleInfo;yuvInfo.extent={1260,2844,1};yuvInfo.format=fmt.format;
    VkImage yuvImage;
    assert(!createImage(d,&yuvInfo,nullptr,&yuvImage));
    dedic.image=yuvImage;importedSource.buffer=yuvBuffer;sourceAlloc.allocationSize=props.allocationSize;
    VkDeviceMemory yuvMemory;
    assert(!allocate(d,&sourceAlloc,nullptr,&yuvMemory));
    assert(!bindImage(d,yuvImage,yuvMemory,0));
    const u8 red[]{81,90,240};
    assert(pwrite(nvHandle.fd,red,1,1422*1280+630)==1);
    assert(pwrite(nvHandle.fd,red+1,2,(2844+711)*1280+630)==2);
    TextureSource converted{};
    converted.image=guestDevice.image(yuvImage);
    converted.base=guestDevice.pixels(converted.image,converted.pitch);
    u8 rgba[16]{};
    converted.pack(rgba,2,2);
    assert(!memcmp(rgba+12,"\xff\0\0\xff",4));
    destroyImage(d,yuvImage,nullptr);drop(d,yuvMemory,nullptr);close(nvHandle.fd);
    puts("MatePad NV12 padded chroma conversion and truncated buffer rejection passed");
    auto mask=local;mask.format=VK_FORMAT_R8_UNORM;mask.extent={513,1,1};mask.usage=7;
    VkImage coverage;
    assert(!createImage(d,&mask,nullptr,&coverage));
    requirements(d,coverage,&need);assert(need.size==513);
    destroyImage(d,coverage,nullptr);
    MeshTest mesh(d,VkRenderPass(1),guestGetDeviceProcAddr);
    {
        DMsg bad{};bad.fmt=VK_FORMAT_R8_UNORM;bad.size=256*128-1;
        Renderer check;
        assert(check.init(nullptr,256,128,false,&bad)==VK_ERROR_FORMAT_NOT_SUPPORTED);
        bad.size++;bad.n=2;
        assert(check.init(nullptr,256,128,false,&bad)==VK_ERROR_FORMAT_NOT_SUPPORTED);
        bad.n=0;bad.fmt=VK_FORMAT_D32_SFLOAT;
        assert(check.init(nullptr,256,128,false,&bad)==VK_ERROR_FORMAT_NOT_SUPPORTED);
        int pair[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET,0,pair));
        u8 raw[4]{};
        assert(send(pair[0],raw,3,0)==3&&!exchangePixels(pair[1],raw,4,false));
        assert(send(pair[0],raw,4,0)==4&&!exchangePixels(pair[1],raw,3,false));
        close(pair[0]);close(pair[1]);
        puts("Rejected invalid offscreen formats, sizes and truncated or oversized packets");
    }
    // Local image passes use the actual host renderer and the guest's byte transport.
    for(auto format:{VK_FORMAT_R8_UNORM,VK_FORMAT_R8G8B8A8_UNORM,VK_FORMAT_B8G8R8A8_UNORM}){
        auto info=im;info.pNext=nullptr;info.format=format;
        info.usage=format==VK_FORMAT_R8_UNORM?4:151;
        VkImage offscreen{};
        assert(!createImage(d,&info,nullptr,&offscreen));
        VkMemoryRequirements req{};requirements(d,offscreen,&req);
        VkMemoryAllocateInfo mi{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,nullptr,req.size,0};
        VkDeviceMemory mem{};
        assert(!allocate(d,&mi,nullptr,&mem)&&!bindImage(d,offscreen,mem,0));
        VkImageViewCreateInfo viewInfo{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        viewInfo.image=offscreen;viewInfo.viewType=VK_IMAGE_VIEW_TYPE_2D;viewInfo.format=format;
        viewInfo.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
        VkImageView v{};assert(!view(d,&viewInfo,nullptr,&v));
        VkAttachmentDescription a{};
        a.format=format;a.samples=VK_SAMPLE_COUNT_1_BIT;a.loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;
        a.storeOp=VK_ATTACHMENT_STORE_OP_STORE;a.finalLayout=VK_IMAGE_LAYOUT_GENERAL;
        VkAttachmentReference ref{0,VK_IMAGE_LAYOUT_GENERAL};
        VkSubpassDescription sub{};sub.colorAttachmentCount=1;sub.pColorAttachments=&ref;
        VkRenderPassCreateInfo pi{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        pi.attachmentCount=pi.subpassCount=1;pi.pAttachments=&a;pi.pSubpasses=&sub;
        VkRenderPass clearPass{},keepPass{};
        assert(!wsi::pass(d,&pi,nullptr,&clearPass));
        a.loadOp=VK_ATTACHMENT_LOAD_OP_LOAD;a.initialLayout=VK_IMAGE_LAYOUT_GENERAL;
        assert(!wsi::pass(d,&pi,nullptr,&keepPass));
        VkFramebufferCreateInfo fi{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,nullptr,0,clearPass,1,&v,256,128,1};
        VkFramebuffer fb{};assert(!framebuffer(d,&fi,nullptr,&fb));
        Command c{};c.device=d;
        auto cb=VkCommandBuffer(&c);
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        assert(!wsi::begin(cb,&bi));
        VkClearValue color{};color.color.float32[0]=color.color.float32[3]=1;
        VkRenderPassBeginInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        rp.framebuffer=fb;rp.renderPass=clearPass;rp.renderArea.extent={256,128};
        rp.clearValueCount=1;rp.pClearValues=&color;
        beginPass(cb,&rp,VK_SUBPASS_CONTENTS_INLINE);
        mesh.draw(cb);
        VkClearAttachment red{};red.aspectMask=VK_IMAGE_ASPECT_COLOR_BIT;red.clearValue=color;
        VkClearRect area{{{110,30},{32,32}},0,1};
        auto clearRect=(PFN_vkCmdClearAttachments)guestGetDeviceProcAddr(d,"vkCmdClearAttachments");
        assert(clearRect);clearRect(cb,1,&red,1,&area);
        Context::endPass(cb);
        rp.renderArea={{32,32},{64,64}};
        beginPass(cb,&rp,VK_SUBPASS_CONTENTS_INLINE);
        Context::endPass(cb);
        rp.renderPass=keepPass;rp.renderArea.extent={256,128};rp.renderArea.offset={0,0};
        rp.clearValueCount=0;rp.pClearValues=nullptr;
        beginPass(cb,&rp,VK_SUBPASS_CONTENTS_INLINE);
        Context::endPass(cb);assert(!endCommand(cb));
        int peers[3];
        for(int j=0;j<3;j++){
            int pair[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET,0,pair));
            connections[2-j]=pair[0];peers[j]=pair[1];
        }
        pending=3;
        std::thread render([&]{
            for(int j=0;j<3;j++){
                DMsg m{};
                assert(d_recv(peers[j],m,nullptr)&&m.type==D_MALEMONY_LOCAL&&m.n==unsigned(j>0));
                malemony_local(peers[j],&m);close(peers[j]);
            }
        });
        VkSubmitInfo work{VK_STRUCTURE_TYPE_SUBMIT_INFO};work.commandBufferCount=1;work.pCommandBuffers=&cb;
        assert(!submit(q,1,&work,nullptr)&&!pending);
        render.join();
        void* pixels=nullptr;assert(!map(d,mem,0,req.size,0,&pixels));
        auto bytes=(u8*)pixels;
        auto redOffset=format==VK_FORMAT_B8G8R8A8_UNORM?2:0;
        assert(bytes[(40*256+128)*(format==VK_FORMAT_R8_UNORM?1:4)+redOffset]==255);
        if(format==VK_FORMAT_R8_UNORM)assert(bytes[64*256+64]==255&&bytes[64*256+192]==0);
        else{
            assert(!memcmp(bytes+4*(64*256+64),format==VK_FORMAT_B8G8R8A8_UNORM?"\0\0\xff\xff":"\xff\0\0\xff",4));
            assert(!memcmp(bytes+4*(64*256+192),"\0\xff\0\xff",4));
        }
        unmap(d,mem);
        destroyFramebuffer(d,fb,nullptr);destroyView(d,v,nullptr);
        destroyPass(d,clearPass,nullptr);destroyPass(d,keepPass,nullptr);
        destroyImage(d,offscreen,nullptr);drop(d,mem,nullptr);
    }
    puts("R8, RGBA8 and BGRA8 guest offscreen draws, partial clears and LOAD passed");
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
    si.magFilter=si.minFilter=VK_FILTER_LINEAR;
    si.addressModeU=VK_SAMPLER_ADDRESS_MODE_REPEAT;
    si.addressModeV=VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
    assert(!sampler(d,&si,nullptr,&di.sampler));
    di.imageLayout=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,nullptr,set,7,0,1,binding.descriptorType,&di};
    updateSets(d,1,&write,0,nullptr);
    binding.descriptorType=VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT;
    VkDescriptorSetLayout inputLayout;
    assert(!setLayout(d,&lci,nullptr,&inputLayout));
    size.type=binding.descriptorType;
    VkDescriptorPool inputPool;
    assert(!descriptorPool(d,&pci,nullptr,&inputPool));
    ai.descriptorPool=inputPool;ai.pSetLayouts=&inputLayout;
    VkDescriptorSet inputSet;
    assert(!allocateSets(d,&ai,&inputSet));
    VkDescriptorImageInfo attachment{VK_NULL_HANDLE,VkImageView(imported),VK_IMAGE_LAYOUT_GENERAL};
    VkWriteDescriptorSet inputWrite{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,nullptr,inputSet,7,0,1,binding.descriptorType,&attachment};
    updateSets(d,1,&inputWrite,0,nullptr);
    VkAttachmentDescription colorAttachment{};
    colorAttachment.format=im.format;colorAttachment.samples=VK_SAMPLE_COUNT_1_BIT;
    colorAttachment.loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;
    VkAttachmentReference shared{0,VK_IMAGE_LAYOUT_GENERAL};
    VkSubpassDescription sub{};
    sub.colorAttachmentCount=sub.inputAttachmentCount=1;
    sub.pColorAttachments=sub.pInputAttachments=&shared;
    VkRenderPassCreateInfo passCreate{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    passCreate.attachmentCount=passCreate.subpassCount=1;
    passCreate.pAttachments=&colorAttachment;passCreate.pSubpasses=&sub;
    VkRenderPass inputPass;
    assert(!wsi::pass(d,&passCreate,nullptr,&inputPass));
    shared.attachment=1;
    VkRenderPass invalidPass;
    assert(wsi::pass(d,&passCreate,nullptr,&invalidPass)==VK_ERROR_FEATURE_NOT_PRESENT);
    shared.attachment=0;
    MeshTest feedback(d,inputPass,guestGetDeviceProcAddr,inputLayout,true);
    #include "malevk-paired.h"
    // V22 recorded seven bindings, update-after-bind pool, binding 0 vertex SSBO.
    // The remaining six are test data. Only bindings zero and six are read.
    VkDescriptorSetLayoutBinding binds[7]{};
    VkDescriptorBindingFlags flags23[7]{};
    for(u32 i=0;i<7;i++){
        binds[i]={i,i==6?VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER:VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                  1,VK_SHADER_STAGE_VERTEX_BIT,nullptr};
        flags23[i]=VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT|VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT;
    }
    VkDescriptorSetLayoutBindingFlagsCreateInfo late{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO,nullptr,7,flags23};
    VkDescriptorSetLayoutCreateInfo blocksInfo{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,&late,
        VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT,7,binds};
    // All seven declarations from the V23 render_service trace.
    {
        VkDescriptorSetLayoutBinding recorded[7]{};
        const u32 stages[]={1,17,1,1,17,17,17};
        for(u32 i=0;i<7;i++)recorded[i]={i,i<4?VK_DESCRIPTOR_TYPE_STORAGE_BUFFER:
            i<6?VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER:VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
            i==6?512u:1u,stages[i],nullptr};
        auto info=blocksInfo;info.pBindings=recorded;
        VkDescriptorSetLayout tableLayout;
        assert(!setLayout(d,&info,nullptr,&tableLayout));
        VkPipelineLayoutCreateInfo pipelineInfo{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        pipelineInfo.setLayoutCount=1;pipelineInfo.pSetLayouts=&tableLayout;
        VkPipelineLayout tablePipeline;
        assert(!wsi::layout(d,&pipelineInfo,nullptr,&tablePipeline));
        VkDescriptorPoolSize capacities[]={{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,4},
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,2},{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,512}};
        VkDescriptorPoolCreateInfo ci24{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,nullptr,
            VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT|VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT,
            2,3,capacities};
        VkDescriptorPool pool24;
        assert(!descriptorPool(d,&ci24,nullptr,&pool24));
        VkDescriptorSetAllocateInfo alloc24{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,nullptr,pool24,1,&tableLayout};
        VkDescriptorSet tbl,other;
        assert(!allocateSets(d,&alloc24,&tbl));
        assert(allocateSets(d,&alloc24,&other)==VK_ERROR_OUT_OF_POOL_MEMORY);
        VkDescriptorImageInfo pair[]={di,di};
        pair[1].imageView=VkImageView(sampleImage);
        VkWriteDescriptorSet last{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,nullptr,tbl,6,510,2,
            VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,pair};
        updateSets(d,1,&last,0,nullptr);
        auto t=(Set*)tbl;
        assert(t->length==512&&t->table[510]==texture&&t->table[511]==sampleImage);
        last.dstArrayElement=511;
        updateSets(d,1,&last,0,nullptr);
        assert(t->table[511]==sampleImage);
        VkCopyDescriptorSet copy24{VK_STRUCTURE_TYPE_COPY_DESCRIPTOR_SET,nullptr,tbl,6,510,tbl,6,0,2};
        updateSets(d,0,nullptr,1,&copy24);
        assert(t->table[0]==texture&&t->table[1]==sampleImage);
        assert(!freeSets(d,pool24,1,&tbl));
        assert(!allocateSets(d,&alloc24,&tbl)&&!((Set*)tbl)->table[511]);
        assert(!resetSets(d,pool24,0));
        dropSetLayout(d,tableLayout,nullptr);
        flags23[6]|=VK_DESCRIPTOR_BINDING_VARIABLE_DESCRIPTOR_COUNT_BIT;
        assert(!setLayout(d,&info,nullptr,&tableLayout));
        u32 actual=17;
        VkDescriptorSetVariableDescriptorCountAllocateInfo variable{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_VARIABLE_DESCRIPTOR_COUNT_ALLOCATE_INFO,nullptr,1,&actual};
        alloc24.pNext=&variable;
        assert(!allocateSets(d,&alloc24,&tbl)&&((Set*)tbl)->length==17);
        flags23[6]=flags23[0];
        dropDescriptorPool(d,pool24,nullptr);dropSetLayout(d,tableLayout,nullptr);
        destroyLayout(d,tablePipeline,nullptr);
        puts("Recorded DDGR layout, 512-slot writes, bounds, copy, reset and variable allocation passed");
    }
    VkDescriptorSetLayout blockLayout;
    flags23[1]=VK_DESCRIPTOR_BINDING_VARIABLE_DESCRIPTOR_COUNT_BIT;
    assert(setLayout(d,&blocksInfo,nullptr,&blockLayout)==VK_ERROR_FEATURE_NOT_PRESENT);
    flags23[1]=flags23[0];
    Geometry badTable{};badTable.topology=3;badTable.tableCount=513;
    assert(!badTable.valid());
    badTable.tableCount=512;badTable.table[511]={1,1,384};
    assert(!badTable.valid());
    badTable.table[511]={1,0,0};assert(!badTable.valid());
    Geometry invalidBlock{};
    invalidBlock.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    invalidBlock.blocks=1;
    invalidBlock.buffers[0]={0,0,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,StorageBytes};
    assert(invalidBlock.valid());
    invalidBlock.buffers[0].bytes++;
    assert(!invalidBlock.valid());
    invalidBlock.buffers[0].bytes=16;
    invalidBlock.buffers[1]=invalidBlock.buffers[0];invalidBlock.blocks=2;
    assert(!invalidBlock.valid());
    binds[3]={3,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1,VK_SHADER_STAGE_FRAGMENT_BIT,nullptr};
    assert(!setLayout(d,&blocksInfo,nullptr,&blockLayout));
    VkDescriptorPoolSize caps23[]={{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,5},{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,1},
                                   {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,1}};
    VkDescriptorPoolCreateInfo pool23{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,nullptr,
        VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT,1,3,caps23};
    VkDescriptorPool blockPool;
    assert(!descriptorPool(d,&pool23,nullptr,&blockPool));
    VkDescriptorSetAllocateInfo getBlocks{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,nullptr,blockPool,1,&blockLayout};
    VkDescriptorSet blockSet;
    assert(!allocateSets(d,&getBlocks,&blockSet));
    MeshTest blockMesh(d,VkRenderPass(1),guestGetDeviceProcAddr,blockLayout,false,true);
    VkBufferCreateInfo bc23{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bc23.size=262144;bc23.usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT|VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;
    VkBuffer blockBuffer;
    assert(!createBuffer(d,&bc23,nullptr,&blockBuffer));
    VkMemoryAllocateInfo alloc23{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,nullptr,bc23.size,0};
    VkDeviceMemory mem23;
    assert(!allocate(d,&alloc23,nullptr,&mem23)&&!bindMemory(d,blockBuffer,mem23,0));
    binding.descriptorType=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    binding.descriptorCount=512;
    VkDescriptorSetLayout tableLayout;
    assert(!setLayout(d,&lci,nullptr,&tableLayout));
    size={binding.descriptorType,512};
    VkDescriptorPool tablePool;
    assert(!descriptorPool(d,&pci,nullptr,&tablePool));
    ai.descriptorPool=tablePool;ai.pSetLayouts=&tableLayout;
    VkDescriptorSet tableSet;
    assert(!allocateSets(d,&ai,&tableSet));
    MeshTest fixed(d,VkRenderPass(1),guestGetDeviceProcAddr,tableLayout,false,false,1);
    MeshTest runtime(d,VkRenderPass(1),guestGetDeviceProcAddr,tableLayout,false,false,2);
    assert(!map(d,memory,0,4,0,&texel));memcpy(texel,"\0\xff\0\xff",4);unmap(d,memory);
    auto tile=di;tile.imageView=VkImageView(sampleImage);
    auto tableWrite=write;tableWrite.dstSet=tableSet;tableWrite.dstArrayElement=3;
    updateSets(d,1,&tableWrite,0,nullptr);
    for(int frame:{0,1,2,3,5,6,4}){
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
        else if(frame!=4)assert(!acquireNative(d,imported,-1,nullptr,nullptr));
        Command c;
        auto cmd=VkCommandBuffer(&c);
        VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        assert(!Context::begin(cmd,&bi));
        VkClearValue clear{};clear.color.float32[frame%4]=1;clear.color.float32[3]=1;
        VkRenderPassBeginInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        rp.renderPass=frame==3?inputPass:VkRenderPass(1);rp.framebuffer=VkFramebuffer(frame<2?imgs[idx]:frame==4?ext:imported);
        rp.renderArea.extent=ci.imageExtent;rp.clearValueCount=1;rp.pClearValues=&clear;
        // DDGR CommandBuilderVk::BeginRenderPassInner supplies screen damage
        // rectangles in a private extension on the render-pass begin info.
        VkRect2D dirty[]={{{0,0},{100,80}},{{190,100},{66,28}}};
        struct Damage {VkStructureType type;const void* next;u32 count;const VkRect2D* rects;};
        Damage damage{VkStructureType(0x7ffffff8),nullptr,2,dirty};
        if(frame==4){
            Command invalid{};invalid.device=d;
            auto bad=VkCommandBuffer(&invalid);
            assert(!wsi::begin(bad,&bi));
            VkBaseInStructure unsupported{VK_STRUCTURE_TYPE_APPLICATION_INFO,nullptr};
            damage.next=&unsupported;rp.pNext=&damage;
            beginPass(bad,&rp,VK_SUBPASS_CONTENTS_INLINE);
            assert(endCommand(bad)==VK_ERROR_FEATURE_NOT_PRESENT);
            damage.next=nullptr;
        }
        beginPass(cmd,&rp,VK_SUBPASS_CONTENTS_INLINE);
        if(frame==2){
            bindSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,blockMesh.layout,0,1,&blockSet,0,nullptr);
            blockMesh.draw(cmd);
        }
        if(frame==3||frame==4)mesh.draw(cmd);
        if(frame>=5){
            auto& program=frame==5?fixed:runtime;
            bindSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,program.layout,0,1,&tableSet,0,nullptr);
            program.draw(cmd);
        }
        if(frame==3){
            bindSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,feedback.layout,0,1,&inputSet,0,nullptr);
            feedback.draw(cmd);
        }
        if(frame==4){
            auto original=di.imageView;
            vi.image=sampleImage;vi.format=sampleInfo.format;
            assert(!view(d,&vi,nullptr,&di.imageView));
            updateSets(d,1,&write,0,nullptr);
            destroyView(d,original,nullptr);
            bindSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,sampled.layout,0,1,&set,0,nullptr);
            sampled.draw(cmd,true);
        }
        Context::endPass(cmd);
        auto endResult=endCommand(cmd);
        if(frame==4){
            assert(rp.pNext==&damage&&damage.rects==dirty);
            fprintf(stderr,"DDGR screen damage vkEndCommandBuffer = %d\n",int(endResult));
        }
        assert(endResult==VK_SUCCESS);
        VkSubmitInfo batch{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        batch.commandBufferCount=1;batch.pCommandBuffers=&cmd;
        if(frame==2){
            VkDescriptorBufferInfo ranges[]={{blockBuffer,16,VK_WHOLE_SIZE},{blockBuffer,32,16}};
            VkWriteDescriptorSet writes[2]{};
            for(u32 j=0;j<2;j++)writes[j]={VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,nullptr,blockSet,
                j*6,0,1,binds[j*6].descriptorType,nullptr,&ranges[j]};
            updateSets(d,2,writes,0,nullptr);
            void* ptr=nullptr;
            assert(!map(d,mem23,0,48,0,&ptr));
            float data[]={1,1,0,1,0,1,1,1};
            memcpy((u8*)ptr+16,data,sizeof data);unmap(d,mem23);
        }
        if(frame==5){
            tableWrite.dstArrayElement=511;tableWrite.pImageInfo=&tile;
            updateSets(d,1,&tableWrite,0,nullptr);
        }
        SemaphoreState release{};
        VkSemaphore finished=VkSemaphore(&release);
        if(frame==4){batch.signalSemaphoreCount=1;batch.pSignalSemaphores=&finished;}
        auto limit=host.ordinaryLimit;
        if(frame==6)host.ordinaryLimit=16;
        assert(!submit(q,1,&batch,nullptr));
        if(frame==4){
            int fenceFd=0;
            assert(!releaseNative(q,1,&finished,ext,&fenceFd)&&fenceFd==-1);
            puts("Damage pass submission signaled the OHOS release semaphore");
        }
        close(endpoint);worker.join();close(pair[1]);host.ordinaryLimit=limit;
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
        }else if(frame!=4){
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
        if(frame==5){
            assert(!memcmp(px,"\0\0\xff\xff",4));
            puts("Push constant selected late-written sampler 511 passed");
        }else if(frame==6){
            assert(!memcmp(px-64*4,"\0\xff\0\xff",4)&&!memcmp(px+64*4,"\0\0\xff\xff",4));
            puts("Nonuniform runtime sampler array slots 3 and 511 passed");
        }else if(frame==4){
            assert(!memcmp(px-64*4,"\0\xff\0\xff",4));
            assert(!memcmp(px+64*4,"\0\0\xff\xff",4));
            puts("Two pipelines, sampled descriptor binding 7 and split frame passed");
        }else if(frame==2){
            assert(!memcmp(px,"\0\xff\0\xff",4));
            puts("Late-bound seven-binding layout with vertex storage and uniform buffers passed");
        }else if(frame==3){
            assert(!memcmp(px,"\xff\xff\0\xff",4));
            puts("Input attachment read of previous green draw produced yellow pixels");
        }else for(int j=0;j<4;j++)assert(px[j]==(j==frame||j==3?255:0));
        vkUnmapMemory(host.dev,host.mem);
    }
    dropDescriptorPool(d,tablePool,nullptr);dropSetLayout(d,tableLayout,nullptr);
    dropDescriptorPool(d,blockPool,nullptr);dropSetLayout(d,blockLayout,nullptr);
    destroyBuffer(d,blockBuffer,nullptr);drop(d,mem23,nullptr);
    dropDescriptorPool(d,inputPool,nullptr);dropSetLayout(d,inputLayout,nullptr);
    destroyPass(d,inputPass,nullptr);
    int releaseFd=7;
    for(int cycle=0;cycle<3;cycle++)assert(!releaseNative(q,0,nullptr,ext,&releaseFd)&&releaseFd==-1);
    VkAttachmentDescription att{};
    att.format=im.format;att.samples=VK_SAMPLE_COUNT_1_BIT;att.loadOp=VK_ATTACHMENT_LOAD_OP_LOAD;
    VkAttachmentReference ref{0,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass{};subpass.colorAttachmentCount=1;subpass.pColorAttachments=&ref;
    VkRenderPassCreateInfo passInfo{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    passInfo.attachmentCount=passInfo.subpassCount=1;passInfo.pAttachments=&att;passInfo.pSubpasses=&subpass;
    VkRenderPass preserve;
    assert(!wsi::pass(d,&passInfo,nullptr,&preserve));
    Command again{};
    auto cb=VkCommandBuffer(&again);
    VkCommandBufferBeginInfo beginInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    assert(!Context::begin(cb,&beginInfo));
    VkRenderPassBeginInfo preserveInfo{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    preserveInfo.renderPass=preserve;preserveInfo.framebuffer=VkFramebuffer(ext);preserveInfo.renderArea.extent=ci.imageExtent;
    beginPass(cb,&preserveInfo,VK_SUBPASS_CONTENTS_INLINE);
    Context::endPass(cb);assert(!Context::end(cb));
    auto& encoded=again.ctx.recorder.b;
    assert(encoded.ops[0].data[4]==1&&!host.replay(encoded,encoded.bytes()));
    VkImageSubresource color{VK_IMAGE_ASPECT_COLOR_BIT,0,0};
    VkSubresourceLayout readback{};
    vkGetImageSubresourceLayout(host.dev,host.image,&color,&readback);
    void* saved=nullptr;
    assert(!vkMapMemory(host.dev,host.mem,0,VK_WHOLE_SIZE,0,&saved));
    VkMappedMemoryRange savedRange{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,nullptr,host.mem,0,VK_WHOLE_SIZE};
    assert(!vkInvalidateMappedMemoryRanges(host.dev,1,&savedRange));
    auto center=(u8*)saved+readback.offset+readback.rowPitch*64+128*4;
    assert(!memcmp(center-64*4,"\0\xff\0\xff",4)&&!memcmp(center+64*4,"\0\0\xff\xff",4));
    vkUnmapMemory(host.dev,host.mem);
    assert(!wsi::begin(cb,&beginInfo));
    VkClearValue clearRed{};clearRed.color.float32[0]=clearRed.color.float32[3]=1;
    auto damage=preserveInfo;
    damage.renderPass=VkRenderPass(1);damage.clearValueCount=1;damage.pClearValues=&clearRed;
    damage.renderArea={{48,48},{32,32}};
    beginPass(cb,&damage,VK_SUBPASS_CONTENTS_INLINE);
    again.ctx.recorder.scissor({{0,0},{~0u,~0u}});
    again.ctx.recorder.scissor({{300,200},{1,1}});
    Context::endPass(cb);
    beginPass(cb,&preserveInfo,VK_SUBPASS_CONTENTS_INLINE);
    Context::endPass(cb);
    assert(!endCommand(cb)&&again.saved==1);
    auto& partial=again.first->recorder.b;
    assert(partial.ops[1].data[2]==256&&partial.ops[2].data[2]==0);
    auto malformed=partial;malformed.ops[0].data[7]=~0u;
    assert(!valid(malformed,malformed.bytes(),256,128));
    // Each pass opens its own renderer session. Return the client sockets
    // directly so Session's destructor sends EOF before the next import.
    int peers[2];
    for(int i=0;i<2;i++){
        int pair[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET,0,pair));
        connections[1-i]=pair[0];peers[i]=pair[1];
    }
    pending=2;
    std::thread ordered([&]{
        for(int peer:peers){
            DMsg msg{};int fd=-1;
            assert(d_recv(peer,msg,&fd)&&msg.type==D_MALEMONY_GPU&&fd>=0);
            close(fd);
            int ok=0;assert(send(peer,&ok,4,0)==4);
            serve(peer,host);close(peer);
        }
    });
    VkSubmitInfo multi{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    multi.commandBufferCount=1;multi.pCommandBuffers=&cb;
    assert(!submit(q,1,&multi,nullptr)&&!pending);
    ordered.join();
    assert(!vkMapMemory(host.dev,host.mem,0,VK_WHOLE_SIZE,0,&saved));
    assert(!vkInvalidateMappedMemoryRanges(host.dev,1,&savedRange));
    center=(u8*)saved+readback.offset+readback.rowPitch*64+128*4;
    assert(!memcmp(center-64*4,"\xff\0\0\xff",4));
    assert(!memcmp(center-81*4,"\0\xff\0\xff",4)&&!memcmp(center+64*4,"\0\0\xff\xff",4));
    vkUnmapMemory(host.dev,host.mem);
    assert(!resetCommand(cb,0)&&!again.first&&!again.last&&!again.saved);
    puts("Partial clear, clipped scissors, second LOAD pass and command reset passed");
    destroyPass(d,preserve,nullptr);
    destroyImage(d,sampleImage,nullptr);drop(d,sampleMemory,nullptr);close(src.fd);
    puts("Padded imported BGRA, R8 storage, LOAD replay and repeated release passed");
    assert(!freeSets(d,pool,1,&set));
    dropDescriptorPool(d,pool,nullptr);dropSampler(d,di.sampler,nullptr);
    destroyView(d,di.imageView,nullptr);destroyImage(d,texture,nullptr);drop(d,memory,nullptr);
    destroyImage(d,ext,nullptr);drop(d,extMemory,nullptr);
    assert(!nativeRefs&&fcntl(handle.fd,F_GETFD)>=0);
    puts("Dedicated OHOS native buffer import, reference lifetime and render passed");
    destroyImage(d,imported,nullptr);
    u32 idx;assert(!acquire(d,chain,UINT64_MAX,nullptr,nullptr,&idx));
    wsi::destroy(d,chain,nullptr); // abort an outstanding buffer
    destroySurface(nullptr,s,nullptr);
    close(target[0]);
    puts("Mock OHOS window and native-buffer paths: FD transfer and real Vulkan RGB readback, indexed and instanced strip passed");
}
