#include <cstring>
static const uint32_t meshFragment[]={
#include "../native/malevk/flat.frag.inc"
};
static const uint32_t meshVertex[]={
#include "../native/malevk/mesh.vert.inc"
};
static const uint32_t sampledFragment[]={
#include "../native/malevk/mesh.frag.inc"
};
static const uint32_t inputFragment[]={
#include "../native/malevk/input.frag.inc"
};
static const uint32_t blockVertex[]={
#include "../native/malevk/blocks.vert.inc"
};
static const uint32_t tableFragment[]={
#include "../native/malevk/table.frag.inc"
};
static const uint32_t runtimeFragment[]={
#include "../native/malevk/runtime.frag.inc"
};
static const uint32_t pairedFragment[]={
#include "../native/malevk/paired.frag.inc"
};
static const uint32_t pairedVertex[]={
#include "../native/malevk/paired.vert.inc"
};
struct MeshTest {
    bool instanced=false;
    VkShaderStageFlags pushStages=VK_SHADER_STAGE_VERTEX_BIT;
    PFN_vkDestroyPipeline callDestroyPipeline;
    PFN_vkDestroyPipelineLayout callDestroyPipelineLayout;
    PFN_vkDestroyBuffer callDestroyBuffer;
    PFN_vkCreateBuffer callCreateBuffer;
    PFN_vkCmdBindPipeline callCmdBindPipeline;
    PFN_vkCmdBindVertexBuffers callCmdBindVertexBuffers;
    PFN_vkCmdBindIndexBuffer callCmdBindIndexBuffer;
    PFN_vkBindBufferMemory callBindBufferMemory;
    PFN_vkCreateGraphicsPipelines callCreateGraphicsPipelines;
    PFN_vkCmdPushConstants callCmdPushConstants;
    PFN_vkDestroyShaderModule callDestroyShaderModule;
    PFN_vkCmdDrawIndexed callCmdDrawIndexed;
    PFN_vkCreatePipelineLayout callCreatePipelineLayout;
    PFN_vkCmdDraw callCmdDraw;
    PFN_vkAllocateMemory callAllocateMemory;
    PFN_vkCreateShaderModule callCreateShaderModule;
    PFN_vkUnmapMemory callUnmapMemory;
    PFN_vkFreeMemory callFreeMemory;
    PFN_vkMapMemory callMapMemory;
    VkDevice d;
    VkPipeline pipeline;
    VkPipelineLayout layout;
    VkBuffer buffer;
    VkDeviceMemory memory;
    explicit MeshTest(VkDevice device,VkRenderPass pass,PFN_vkGetDeviceProcAddr get,VkDescriptorSetLayout sample=nullptr,bool feedback=false,bool blocks=false,int array=0,bool dual=false):d(device){
        if(array==1)pushStages|=VK_SHADER_STAGE_FRAGMENT_BIT;
#define LOAD(n) call##n=(PFN_vk##n)get(d,"vk" #n);assert(call##n);
        LOAD(DestroyPipeline)
        LOAD(DestroyPipelineLayout)
        LOAD(DestroyBuffer)
        LOAD(CreateBuffer)
        LOAD(CmdBindPipeline)
        LOAD(CmdBindVertexBuffers)
        LOAD(CmdBindIndexBuffer)
        LOAD(BindBufferMemory)
        LOAD(CreateGraphicsPipelines)
        LOAD(CmdPushConstants)
        LOAD(DestroyShaderModule)
        LOAD(CmdDrawIndexed)
        LOAD(CreatePipelineLayout)
        LOAD(CmdDraw)
        LOAD(AllocateMemory)
        LOAD(CreateShaderModule)
        LOAD(UnmapMemory)
        LOAD(FreeMemory)
        LOAD(MapMemory)
#undef LOAD
        VkShaderModuleCreateInfo sm{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        VkShaderModule modules[2];
        sm.codeSize=blocks?sizeof(blockVertex):sizeof(meshVertex);sm.pCode=blocks?blockVertex:meshVertex;
        if(dual){sm.codeSize=sizeof pairedVertex;sm.pCode=pairedVertex;instanced=true;}
        assert(!callCreateShaderModule(d,&sm,nullptr,&modules[0]));
        sm.codeSize=blocks?sizeof(meshFragment):feedback?sizeof(inputFragment):sample?sizeof(sampledFragment):sizeof(meshFragment);sm.pCode=blocks?meshFragment:feedback?inputFragment:sample?sampledFragment:meshFragment;
        if(array==1){sm.codeSize=sizeof tableFragment;sm.pCode=tableFragment;}
        if(array==2){sm.codeSize=sizeof runtimeFragment;sm.pCode=runtimeFragment;}
        if(dual){sm.codeSize=sizeof pairedFragment;sm.pCode=pairedFragment;}
        assert(!callCreateShaderModule(d,&sm,nullptr,&modules[1]));
        VkPipelineShaderStageCreateInfo stages[2]={
            {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,nullptr,0,VK_SHADER_STAGE_VERTEX_BIT,modules[0],"main"},
            {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,nullptr,0,VK_SHADER_STAGE_FRAGMENT_BIT,modules[1],"main"}};
        uint32_t selected=511;
        VkSpecializationMapEntry entry{9,0,4};
        VkSpecializationInfo spec{1,&entry,4,&selected};
        if(array==1)stages[1].pSpecializationInfo=&spec;
        VkPushConstantRange range{pushStages,0,dual?32u:16u};
        VkPipelineLayoutCreateInfo lc{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,nullptr,0,0,nullptr,1,&range};
        // The block shaders never access set 1. Leave it unbound.
        VkDescriptorSetLayout layouts[]={sample,sample};
        if(sample){lc.setLayoutCount=blocks?2:1;lc.pSetLayouts=layouts;}
        assert(!callCreatePipelineLayout(d,&lc,nullptr,&layout));
        VkVertexInputBindingDescription binding{0,8,VK_VERTEX_INPUT_RATE_VERTEX};
        VkVertexInputAttributeDescription attr{0,0,blocks?VK_FORMAT_R16G16_SFLOAT:VK_FORMAT_R32G32_SFLOAT,0};
        VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,nullptr,0,1,&binding,1,&attr};
        VkVertexInputBindingDescription streams[]={binding,{2,8,VK_VERTEX_INPUT_RATE_INSTANCE}};
        VkVertexInputAttributeDescription attrs[]={attr,{1,2,VK_FORMAT_R32_UINT,0},{2,2,VK_FORMAT_R32_SFLOAT,4}};
        if(dual){
            vi.pVertexBindingDescriptions=streams;vi.vertexBindingDescriptionCount=2;
            vi.pVertexAttributeDescriptions=attrs;vi.vertexAttributeDescriptionCount=3;
        }
        VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        ia.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP;
        VkViewport view{0,0,256,128,0,1};
        VkRect2D clip{{0,0},{256,128}};
        if(sample&&!array)clip={{128,0},{128,128}};
        VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,nullptr,0,1,&view,1,&clip};
        VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        rs.lineWidth=1;
        VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        ms.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
        VkPipelineColorBlendAttachmentState blend{};blend.colorWriteMask=15;
        if(array){
            blend.blendEnable=VK_TRUE;
            blend.srcColorBlendFactor=blend.srcAlphaBlendFactor=VK_BLEND_FACTOR_ONE;
            blend.dstColorBlendFactor=blend.dstAlphaBlendFactor=VK_BLEND_FACTOR_ZERO;
        }
        VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        VkPipelineColorBlendAttachmentState outputs[]={blend,blend};
        outputs[1].colorWriteMask=VK_COLOR_COMPONENT_R_BIT;
        cb.attachmentCount=dual?2:1;cb.pAttachments=outputs;
        VkGraphicsPipelineCreateInfo ci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        ci.stageCount=2;ci.pStages=stages;ci.pVertexInputState=&vi;ci.pInputAssemblyState=&ia;
        ci.pViewportState=&vp;ci.pRasterizationState=&rs;ci.pMultisampleState=&ms;
        ci.pColorBlendState=&cb;ci.layout=layout;ci.renderPass=pass;
        assert(!callCreateGraphicsPipelines(d,nullptr,1,&ci,nullptr,&pipeline));
        for(auto module:modules)callDestroyShaderModule(d,module,nullptr);
        VkBufferCreateInfo bc{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bc.size=blocks?215296:dual?104:64;bc.usage=VK_BUFFER_USAGE_VERTEX_BUFFER_BIT|VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
        assert(!callCreateBuffer(d,&bc,nullptr,&buffer));
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,nullptr,bc.size,0};
        assert(!callAllocateMemory(d,&ai,nullptr,&memory));
        assert(!callBindBufferMemory(d,buffer,memory,0));
        void* bytes;
        assert(!callMapMemory(d,memory,0,dual?104:64,0,&bytes));
        if(dual){
            uint32_t data[10]={0,0,0,0,0,0,1,0x3f800000,1,0x3f800000};
            memcpy((uint8_t*)bytes+64,data,sizeof data);
        }
        uint16_t indices[]={7,0,1,2,3};
        float vertices[]={0,0,-1,-1,1,-1,-1,1,1,1};
        memcpy(bytes,indices,sizeof indices);
        if(blocks){
            uint16_t half[20]{};
            for(int i=0;i<10;i++)half[4*(i/2)+i%2]=vertices[i]<0?0xbc00:vertices[i]>0?0x3c00:0;
            memcpy((uint8_t*)bytes+16,half,sizeof half);
        }else memcpy((uint8_t*)bytes+16,vertices,sizeof vertices);
        callUnmapMemory(d,memory);
    }
    void draw(VkCommandBuffer cmd,bool sampled=false){
        VkDeviceSize off=16;
        callCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,pipeline);
        callCmdBindVertexBuffers(cmd,0,1,&buffer,&off);
        if(instanced){off=64;callCmdBindVertexBuffers(cmd,2,1,&buffer,&off);}
        callCmdBindIndexBuffer(cmd,buffer,0,VK_INDEX_TYPE_UINT16);
        float red[]={1,0,0,1},green[]={0,1,0,1};
        if(instanced){float identity[]={1,0,0,1};callCmdPushConstants(cmd,layout,pushStages,16,16,identity);}
        callCmdPushConstants(cmd,layout,pushStages,0,16,red);
        callCmdDraw(cmd,4,2,1,3);
        if(sampled)green[0]=green[2]=1;
        callCmdPushConstants(cmd,layout,pushStages,0,16,green);
        callCmdDrawIndexed(cmd,4,2,1,1,3);
    }
    ~MeshTest(){
        callDestroyPipeline(d,pipeline,nullptr);callDestroyPipelineLayout(d,layout,nullptr);
        callDestroyBuffer(d,buffer,nullptr);callFreeMemory(d,memory,nullptr);
    }
};
