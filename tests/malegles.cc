#define SYSTEM_NEW
#include "link.h"
#include <cassert>
#include <thread>
extern "C" void malemony_gles(int,u32,u32);
extern "C" int check_gles(const char*);
int main(int argc,char** argv){
    assert(argc==2);
    void* lib=dlopen(argv[1],RTLD_LOCAL|RTLD_NOW);
    assert(lib);
    auto set=(void(*)(int))dlsym(lib,"setClient");
    assert(set);
    int pair[2];
    assert(!socketpair(AF_UNIX,SOCK_SEQPACKET,0,pair));
    set(pair[0]);
    std::thread worker([&]{
        DMsg m{};int fd=-1;
        assert(d_recv(pair[1],m,&fd)&&m.type==D_MALEMONY_GLES&&fd==-1);
        malemony_gles(pair[1],m.w,m.h);
        close(pair[1]);
    });
    int result=check_gles(argv[1]);
    close(pair[0]);worker.join();
    if(result)fprintf(stderr,"GLES stage %d failed\n",result);
    assert(!result);
    assert(!socketpair(AF_UNIX,SOCK_SEQPACKET,0,pair));
    set(pair[0]);
    std::thread second([&]{
        DMsg m{};int fd=-1;
        assert(d_recv(pair[1],m,&fd)&&m.type==D_MALEMONY_GLES&&fd==-1);
        malemony_gles(pair[1],m.w,m.h);
        close(pair[1]);
    });
    auto openWindow=(int(*)(void*,u32,u32))dlsym(lib,"maleglesOpenWindow");
    auto swap=(int(*)())dlsym(lib,"maleglesSwapBuffers");
    auto clear=(void(*)(u32))dlsym(lib,"glClear");
    auto color=(void(*)(float,float,float,float))dlsym(lib,"glClearColor");
    auto finish=(void(*)())dlsym(lib,"maleglesClose");
    int fd=memfd_create("window",0);
    constexpr int stride=257*4+64,size=stride*129;
    assert(fd>=0&&!ftruncate(fd,size));
    assert(openWindow(&fd,257,129));
    for(int i=0;i<3;i++){
        color(i==0,i==1,i==2,1);clear(0x4000);
        assert(swap());
        unsigned char pixels[size];
        assert(pread(fd,pixels,size,0)==size);
        for(int y=0;y<129;y++){
            assert(pixels[y*stride+i]==255&&pixels[y*stride+256*4+i]==255);
            assert(!pixels[y*stride+257*4]);
        }
    }
    assert(!ftruncate(fd,1)&&!swap());
    finish();close(fd);close(pair[0]);second.join();
    puts("GLES OHOS window: three padded frames and short allocation abort passed");
    puts("GLES socket bridge: shader compilation, client array draw and RGBA readback passed");
}
