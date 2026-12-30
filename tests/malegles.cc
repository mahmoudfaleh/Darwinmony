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
    puts("GLES socket bridge: shader compilation, client array draw and RGBA readback passed");
}
