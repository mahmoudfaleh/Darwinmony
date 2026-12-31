#include "malevk-dual.h"
#include "../native/malevk/render.cc"
#include <cassert>
#include <initializer_list>
#include <thread>
#include <unistd.h>
#include <cstdio>

int main(int argc,char** argv){
    using namespace malevk;
    assert(argc==2);
    int pair[2];
    assert(!socketpair(AF_UNIX,SOCK_SEQPACKET,0,pair));
    Renderer host;
    assert(host.init(nullptr,256,128)==VK_SUCCESS);
    static Upload bad{};
    bad.magic=TextureMagic;bad.width=bad.height=1;
    bad.vsBytes=sizeof(textureVs);bad.fsBytes=sizeof(textureFs);
    memcpy(bad.data,textureVs,sizeof(textureVs));
    memcpy(bad.data+bad.vsBytes/4,textureFs,sizeof(textureFs));
    assert(bad.valid(bad.bytes()));
    assert(host.upload(bad,bad.bytes()-1)==VK_ERROR_FEATURE_NOT_PRESENT);
    bad.data[7]^=1;
    assert(host.upload(bad,bad.bytes())==VK_ERROR_FEATURE_NOT_PRESENT);
    bad.width=~0u;
    assert(host.upload(bad,bad.bytes())==VK_ERROR_FEATURE_NOT_PRESENT);
    // Valid modules in isolation can still be incompatible as a pair.
    bad.width=1;bad.magic=DualMagic;bad.fsBytes=sizeof(sparseFs);
    memcpy(bad.data,textureVs,sizeof(textureVs));
    memcpy(bad.data+bad.vsBytes/4,sparseFs,sizeof(sparseFs));
    assert(host.upload(bad,bad.bytes())==VK_ERROR_FEATURE_NOT_PRESENT);
    bad.vsBytes=sizeof(sparseVs);
    memcpy(bad.data,sparseVs,sizeof(sparseVs));
    memcpy(bad.data+bad.vsBytes/4,sparseFs,sizeof(sparseFs));
    ShaderLayout spec;
    assert(spec.reflect(bad,bad.bytes()));
    assert(spec.count==2 && spec.sets==4 && spec.slots[0].set==1 && spec.slots[0].binding==7);
    assert(spec.slots[1].set==3 && spec.slots[1].binding==17);
    bad.magic=TextureMagic;
    assert(host.upload(bad,bad.bytes())==VK_ERROR_FEATURE_NOT_PRESENT);
    ShaderLayout limits;
    assert(!limits.add(4,0,VK_SHADER_STAGE_FRAGMENT_BIT,false));
    assert(!limits.add(1,1024,VK_SHADER_STAGE_FRAGMENT_BIT,false));
    assert(limits.add(1,3,VK_SHADER_STAGE_FRAGMENT_BIT,false));
    assert(!limits.add(1,3,VK_SHADER_STAGE_FRAGMENT_BIT,false));
    assert(limits.add(1,3,VK_SHADER_STAGE_VERTEX_BIT,false));
    assert(limits.count==1);
    std::thread t([&]{
        DMsg hello{};
        iovec io{&hello,sizeof hello};
        msghdr msg{};
        msg.msg_iov=&io; msg.msg_iovlen=1;
        alignas(cmsghdr) char control[CMSG_SPACE(sizeof(int))]={};
        msg.msg_control=control;msg.msg_controllen=sizeof control;
        assert(recvmsg(pair[1],&msg,0)==D_HEAD && hello.type==D_MALEMONY_GPU);
        auto c=CMSG_FIRSTHDR(&msg);
        assert(c && c->cmsg_type==SCM_RIGHTS);
        int fd;memcpy(&fd,CMSG_DATA(c),sizeof fd);close(fd);
        int32_t ok=0;
        assert(send(pair[1],&ok,4,0)==4);
        serve(pair[1],host);
        close(pair[1]);
    });
    {
        Loader l;
        assert(!l.open(pair[1],256,128,pair[0],argv[1]));
        assert(!l.get(l.device,"vkCmdDispatch"));
        VkDeviceMemory mem{};
        VkMemoryAllocateInfo info{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        info.allocationSize=~0ull;
        assert(l.allocate(l.device,&info,nullptr,&mem)==VK_ERROR_OUT_OF_DEVICE_MEMORY);
        info.allocationSize=256;
        assert(!l.allocate(l.device,&info,nullptr,&mem));
        void* ptr;
        assert(l.map(l.device,mem,250,7,0,&ptr)==VK_ERROR_MEMORY_MAP_FAILED);
        assert(!l.map(l.device,mem,0,256,0,&ptr));
        assert(l.map(l.device,mem,0,256,0,&ptr)==VK_ERROR_MEMORY_MAP_FAILED);
        l.unmap(l.device,mem);
        l.freeMemory(l.device,mem,nullptr);
        assert(l.map(l.device,mem,0,4,0,&ptr)==VK_ERROR_MEMORY_MAP_FAILED);
        VkShaderModule shader{};
        VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        ci.codeSize=19;ci.pCode=textureFs;
        assert(l.create(l.device,&ci,nullptr,&shader)==VK_ERROR_FEATURE_NOT_PRESENT);
        {
            Pair p{l};
            assert(!p.prepare());
            assert(l.bindImage(l.device,p.images[0],p.memory,0)!=VK_SUCCESS);
            VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
            ci.imageType=VK_IMAGE_TYPE_2D;ci.extent={64,64,1};ci.format=VK_FORMAT_R8G8B8A8_UNORM;
            ci.arrayLayers=ci.mipLevels=1;ci.samples=VK_SAMPLE_COUNT_1_BIT;
            ci.tiling=VK_IMAGE_TILING_LINEAR;ci.usage=VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
            ci.initialLayout=VK_IMAGE_LAYOUT_PREINITIALIZED;
            VkImage extra{};
            assert(!l.createImage(l.device,&ci,nullptr,&extra));
            for(u32 offset:{1u,0u,32768u})assert(l.bindImage(l.device,extra,p.memory,offset)!=VK_SUCCESS);
            l.destroyImage(l.device,extra,nullptr);
            l.freeMemory(l.device,p.memory,nullptr);p.memory={};
            assert(p.upload()!=VK_SUCCESS);
        }
        assert(checker(l,129)==VK_ERROR_FEATURE_NOT_PRESENT);
        for(unsigned i=0;i<20;i++){
            assert(!checker(l,i%2?64:128));
            assert(!scene(l.p,256,128));
            assert(!scene(l.p,256,128));
        }
#ifdef TEST_SPARSE
        assert(!dual(l,64,true));
        assert(!scene(l.p,256,128,true));
#elif defined(TEST_DUAL)
        for(u32 edge:{128u,63u,64u}){
            assert(!dual(l,edge));
            assert(!scene(l.p,256,128));
        }
#endif
    }
    t.join();
    VkImageSubresource sub{VK_IMAGE_ASPECT_COLOR_BIT,0,0};
    VkSubresourceLayout layout;
    vkGetImageSubresourceLayout(host.dev,host.image,&sub,&layout);
    void* ptr;
    assert(!vkMapMemory(host.dev,host.mem,0,VK_WHOLE_SIZE,0,&ptr));
    VkMappedMemoryRange range{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE,nullptr,host.mem,0,VK_WHOLE_SIZE};
    assert(!vkInvalidateMappedMemoryRanges(host.dev,1,&range));
    auto pixel=[&](int x,int y){return (unsigned char*)ptr+layout.offset+layout.rowPitch*y+x*4;};
    assert(pixel(85,64)[1]==64 && pixel(100,64)[1]==255);
#ifdef TEST_SPARSE
    assert(pixel(169,64)[0]==255 && pixel(180,64)[0]==64 && pixel(169,74)[0]==255);
    assert(host.textures[0].setCount==4);
    puts("Sparse descriptor sets 1/3, bindings 7/17, location 5, split push constants passed");
#elif defined(TEST_DUAL)
    assert(pixel(169,64)[0]==255 && pixel(180,64)[0]==255 && pixel(169,74)[0]==64);
    puts("Dual texture samples and aligned image bindings passed");
#else
    assert(pixel(169,64)[0]==255 && pixel(180,64)[0]==64);
#endif
    assert(pixel(1,1)[2]==33);
    vkUnmapMemory(host.dev,host.mem);
    puts("Dynamic loader, resource bounds, 20 texture replacements, 40 submissions and checker samples passed");
}
