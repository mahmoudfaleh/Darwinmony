// Vulkan display queue for the VM. No guest pointers, handles or shader code.
#include <vulkan/vulkan.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "restore.h"
typedef struct {VkBuffer buf;VkDeviceMemory mem;unsigned char *ptr;size_t capacity;} Mapping;
typedef struct {
    VkInstance instance;
    VkPhysicalDevice physical;
    VkDevice device;
    VkQueue queue;
    VkCommandPool pool;
    VkCommandBuffer cmd;
    VkDescriptorSetLayout dsl;
    VkPipelineLayout layout;
    VkPipeline pipeline;
    VkDescriptorPool dp;
    VkDescriptorSet set;
    Mapping in,out;
    uint32_t w,h;
    unsigned long frames;
} Restore;
static void unmap(Restore*c,Mapping*m){
    if(m->ptr)vkUnmapMemory(c->device,m->mem);
    if(m->buf)vkDestroyBuffer(c->device,m->buf,NULL);
    if(m->mem)vkFreeMemory(c->device,m->mem,NULL);
    *m=(Mapping){0};
}
static int reserve(Restore*c,Mapping*m,size_t size){
    if(size<=m->capacity)return 1;
    unmap(c,m);
    VkBufferCreateInfo b={.sType=VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,.size=size,.usage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT};
    if(vkCreateBuffer(c->device,&b,NULL,&m->buf))return 0;
    VkMemoryRequirements r;
    vkGetBufferMemoryRequirements(c->device,m->buf,&r);
    VkPhysicalDeviceMemoryProperties types;
    vkGetPhysicalDeviceMemoryProperties(c->physical,&types);
    uint32_t flags=VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    for(uint32_t i=0;i<types.memoryTypeCount;i++){
        if(!(r.memoryTypeBits&(1u<<i))||(types.memoryTypes[i].propertyFlags&flags)!=flags)continue;
        VkMemoryAllocateInfo a={VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,NULL,r.size,i};
        if(vkAllocateMemory(c->device,&a,NULL,&m->mem)||
           vkBindBufferMemory(c->device,m->buf,m->mem,0)||
           vkMapMemory(c->device,m->mem,0,size,0,(void**)&m->ptr))return 0;
        m->capacity=size;
        return 1;
    }
    return 0;
}
void restore_destroy(void*ctx){
    Restore*c=ctx;if(!c)return;
    if(c->device){
        vkDeviceWaitIdle(c->device);
        unmap(c,&c->in);unmap(c,&c->out);
        vkDestroyCommandPool(c->device,c->pool,NULL);
        vkDestroyPipeline(c->device,c->pipeline,NULL);
        vkDestroyDescriptorPool(c->device,c->dp,NULL);
        vkDestroyPipelineLayout(c->device,c->layout,NULL);
        vkDestroyDescriptorSetLayout(c->device,c->dsl,NULL);
        vkDestroyDevice(c->device,NULL);
    }
    if(c->instance)vkDestroyInstance(c->instance,NULL);
    free(c);
}
#define TRY(expr) do{VkResult error=(expr);if(error!=VK_SUCCESS){fprintf(stderr,"Darwinmony Vulkan line %d failed (%d)\n",__LINE__,error);goto fail;}}while(0)
void *restore_create(uint32_t w,uint32_t h){
    if(!w||!h||w>4096||h>4096||w*h%256||w*h/256>65535)return NULL;
    Restore*c=calloc(1,sizeof *c);if(!c)return NULL;
    c->w=w;c->h=h;
    VkApplicationInfo app={.sType=VK_STRUCTURE_TYPE_APPLICATION_INFO,.pApplicationName="Darwinmony",.apiVersion=VK_API_VERSION_1_1};
    VkInstanceCreateInfo instance={.sType=VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,.pApplicationInfo=&app};
    TRY(vkCreateInstance(&instance,NULL,&c->instance));
    uint32_t n=1;
    VkResult result=vkEnumeratePhysicalDevices(c->instance,&n,&c->physical);
    if(!n||(result!=VK_SUCCESS&&result!=VK_INCOMPLETE))goto fail;
    VkPhysicalDeviceProperties prop;
    vkGetPhysicalDeviceProperties(c->physical,&prop);
    fprintf(stderr,"Darwinmony Vulkan via MoltenVK: %s\n",prop.deviceName);
    VkQueueFamilyProperties families[32];n=32;
    vkGetPhysicalDeviceQueueFamilyProperties(c->physical,&n,families);
    uint32_t q=0;
    while(q<n&&!(families[q].queueFlags&VK_QUEUE_COMPUTE_BIT))q++;
    if(q==n)goto fail;
    float priority=1;
    VkDeviceQueueCreateInfo qi={VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,NULL,0,q,1,&priority};
    VkDeviceCreateInfo di={VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,NULL,0,1,&qi};
    TRY(vkCreateDevice(c->physical,&di,NULL,&c->device));
    vkGetDeviceQueue(c->device,q,0,&c->queue);
    VkCommandPoolCreateInfo pool={VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,NULL,VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,q};
    TRY(vkCreateCommandPool(c->device,&pool,NULL,&c->pool));
    VkCommandBufferAllocateInfo ai={VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,NULL,c->pool,VK_COMMAND_BUFFER_LEVEL_PRIMARY,1};
    TRY(vkAllocateCommandBuffers(c->device,&ai,&c->cmd));
    VkDescriptorSetLayoutBinding bindings[2];
    for(int i=0;i<2;i++)bindings[i]=(VkDescriptorSetLayoutBinding){i,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,1,VK_SHADER_STAGE_COMPUTE_BIT,NULL};
    VkDescriptorSetLayoutCreateInfo sl={VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,NULL,0,2,bindings};
    TRY(vkCreateDescriptorSetLayout(c->device,&sl,NULL,&c->dsl));

    VkPipelineLayoutCreateInfo layout={VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,NULL,0,1,&c->dsl,0,NULL};
    TRY(vkCreatePipelineLayout(c->device,&layout,NULL,&c->layout));
    VkDescriptorPoolSize ps={VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,2};
    VkDescriptorPoolCreateInfo dp={VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,NULL,0,1,1,&ps};
    TRY(vkCreateDescriptorPool(c->device,&dp,NULL,&c->dp));
    VkDescriptorSetAllocateInfo set={VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,NULL,c->dp,1,&c->dsl};
    TRY(vkAllocateDescriptorSets(c->device,&set,&c->set));
    VkShaderModuleCreateInfo shader={VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,NULL,0,sizeof restore_spv,restore_spv};
    VkShaderModule mod;
    TRY(vkCreateShaderModule(c->device,&shader,NULL,&mod));
    VkComputePipelineCreateInfo pipe={.sType=VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,.layout=c->layout,
        .stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,NULL,0,VK_SHADER_STAGE_COMPUTE_BIT,mod,"main",NULL}};
    result=vkCreateComputePipelines(c->device,VK_NULL_HANDLE,1,&pipe,NULL,&c->pipeline);
    vkDestroyShaderModule(c->device,mod,NULL);
    if(result||!reserve(c,&c->out,w*h*4))goto fail;
    if(!reserve(c,&c->in,(size_t)w*h/256*1028))goto fail;
    memset(c->out.ptr,0,w*h*4);
    return c;
fail:
    restore_destroy(c);return NULL;
}

// Each workgroup owns a distinct output block. Reject overlapping or
// out-of-range writes before submitting the fixed pipeline.
int restore_apply(void *ctx,const void *packet,uint32_t groups,void *rgba){
    Restore*c=ctx;
    if(!c||!rgba||groups>c->w*c->h/256)return 0;
    if(!groups){memcpy(rgba,c->out.ptr,c->out.capacity);return 1;}
    if(!packet)return 0;
    memcpy(c->in.ptr,packet,groups*1028);
    uint32_t previous=0;
    for(uint32_t i=0;i<groups;i++){
        uint32_t block;
        memcpy(&block,c->in.ptr+1028*i,4);
        if(block>=c->w*c->h/256||(i&&block<=previous))return 0;
        previous=block;
    }
    VkDescriptorBufferInfo buffers[]={{c->in.buf,0,groups*1028},{c->out.buf,0,c->out.capacity}};
    VkWriteDescriptorSet writes[2];
    for(int i=0;i<2;i++)writes[i]=(VkWriteDescriptorSet){VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,NULL,c->set,i,0,1,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,NULL,&buffers[i],NULL};
    vkUpdateDescriptorSets(c->device,2,writes,0,NULL);
    TRY(vkResetCommandBuffer(c->cmd,0));
    VkCommandBufferBeginInfo begin={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    TRY(vkBeginCommandBuffer(c->cmd,&begin));
    vkCmdBindPipeline(c->cmd,VK_PIPELINE_BIND_POINT_COMPUTE,c->pipeline);
    vkCmdBindDescriptorSets(c->cmd,VK_PIPELINE_BIND_POINT_COMPUTE,c->layout,0,1,&c->set,0,NULL);
    vkCmdDispatch(c->cmd,groups,1,1);
    VkMemoryBarrier barrier={VK_STRUCTURE_TYPE_MEMORY_BARRIER,NULL,VK_ACCESS_SHADER_WRITE_BIT,VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(c->cmd,VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&barrier,0,NULL,0,NULL);
    TRY(vkEndCommandBuffer(c->cmd));
    VkSubmitInfo si={.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&c->cmd};
    TRY(vkQueueSubmit(c->queue,1,&si,VK_NULL_HANDLE));
    TRY(vkQueueWaitIdle(c->queue));
    if(!(c->frames++%250))fprintf(stderr,"Vulkan frame %lu: %u blocks on GPU\n",c->frames,groups);
    memcpy(rgba,c->out.ptr,c->w*c->h*4);
    return 1;
fail:return 0;
}
