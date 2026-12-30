#include "malevk-scene.h"
#include "../native/malevk/render.cc"
#include <cassert>
#include <thread>
#include <unistd.h>
#include <cstdio>

int main(){
    using namespace malevk;
    int pair[2];
    assert(!socketpair(AF_UNIX,SOCK_SEQPACKET,0,pair));
    Renderer host;
    assert(host.init(nullptr,256,128)==VK_SUCCESS);
    std::thread t([&]{serve(pair[1],host);});
    Context ctx; ctx.w=256; ctx.h=128; ctx.socket=pair[0]; auto& guest=ctx.recorder;
    for(int i=0;i<32;i++){
        assert(scene(ctx.profile(),256,128)==VK_SUCCESS);
    }
    Batch b=guest.b;
    assert(!valid(b,b.bytes()-1,256,128));
    assert(!valid(b,b.bytes(),257,128));
    b.ops[1].code=Draw;
    assert(!valid(b,b.bytes(),256,128));
    b=guest.b; b.ops[3].data[2]=~0u;
    assert(!valid(b,b.bytes(),256,128));
    b=guest.b; b.count=MaxOps+1;
    assert(!valid(b,sizeof b,256,128));
    int32_t status=0;
    assert(send(pair[0],&b,sizeof b,0)==sizeof b);
    assert(recv(pair[0],&status,4,0)==4 && status==VK_ERROR_FEATURE_NOT_PRESENT);
    t.join();
    close(pair[0]);close(pair[1]);
    VkImageSubresource sub{VK_IMAGE_ASPECT_COLOR_BIT,0,0};
    VkSubresourceLayout layout;
    vkGetImageSubresourceLayout(host.dev,host.image,&sub,&layout);
    void* ptr;
    assert(!vkMapMemory(host.dev,host.mem,0,VK_WHOLE_SIZE,0,&ptr));
    VkMappedMemoryRange range{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,nullptr,host.mem,0,VK_WHOLE_SIZE};
    assert(!vkInvalidateMappedMemoryRanges(host.dev,1,&range));
    auto pixel=[&](int x,int y){return (unsigned char*)ptr+layout.offset+layout.rowPitch*y+x*4;};
    assert(!memcmp(pixel(85,64),"\0\xff\xff\xff",4));
    assert(!memcmp(pixel(169,64),"\xff\x40\x80\xff",4));
    assert(pixel(1,1)[2]==33);
    assert(pixel(127,106)[0]==0 && pixel(128,106)[0]==255);
    vkUnmapMemory(host.dev,host.mem);
    puts("32 submissions, color and scissor samples, invalid packets passed");
}
