#pragma once
#include "../drivers/vulkan/malevk-dispatch.h"
inline VkResult scene(malevk::Profile vk,u32 w,u32 h,bool split=false){
    VkCommandBuffer c=vk.cmd;
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    if(auto r=vk.begin(c,&begin))return r;
    VkClearValue bg{};
    bg.color={{0.015f,0.04f,0.13f,1}};
    VkRenderPassBeginInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    pass.renderPass=vk.pass; pass.framebuffer=vk.fb; pass.renderArea.extent={w,h};
    pass.clearValueCount=1; pass.pClearValues=&bg;
    vk.beginPass(c,&pass,VK_SUBPASS_CONTENTS_INLINE);
    vk.bind(c,VK_PIPELINE_BIND_POINT_GRAPHICS,vk.pipeline);
    VkViewport vp{0,0,float(w),float(h),0,1};
    vk.viewport(c,0,1,&vp);
    VkRect2D rect{{0,0},{w,h}};
    vk.scissor(c,0,1,&rect);
    malevk::PushData p={{{-.92f,.74f,0,1},{-.31f,-.78f,0,1},{.3f,.74f,0,1}},{0,1,1,1}};
    if(split){
        vk.push(c,vk.layout,VK_SHADER_STAGE_VERTEX_BIT,0,48,p.pos);
        vk.push(c,vk.layout,VK_SHADER_STAGE_FRAGMENT_BIT,48,16,p.color);
    }else vk.push(c,vk.layout,VK_SHADER_STAGE_VERTEX_BIT,0,sizeof p,&p);
    vk.draw(c,3,1,0,0);
    for(auto& v:p.pos)v[0]+=.62f;
    p.color[0]=1; p.color[1]=.25f; p.color[2]=.5f;
    rect={{int(w/2),0},{w-w/2,h}};
    vk.scissor(c,0,1,&rect);
    if(split){
        vk.push(c,vk.layout,VK_SHADER_STAGE_VERTEX_BIT,0,48,p.pos);
        vk.push(c,vk.layout,VK_SHADER_STAGE_FRAGMENT_BIT,48,16,p.color);
    }else vk.push(c,vk.layout,VK_SHADER_STAGE_VERTEX_BIT,0,sizeof p,&p);
    vk.draw(c,3,1,0,0);
    vk.endPass(c);
    if(auto r=vk.end(c))return r;
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount=1; submit.pCommandBuffers=&c;
    return vk.submit(vk.queue,1,&submit,VK_NULL_HANDLE);
}
