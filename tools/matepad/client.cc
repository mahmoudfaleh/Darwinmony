#include <initializer_list>
#include "../../drivers/display/composer.cc"

#include "../../tests/malevk-dual.h"
#include <jni.h>

extern "C" int HiLogPrint(int,int,unsigned,const char*,const char*,...){ return 0; }
static bool signaled(int fd,int ms){
    pollfd p{fd,POLLIN,0};
    return fd>=0 && poll(&p,1,ms)==1 && p.revents==POLLIN;
}
extern "C" JNIEXPORT jstring JNICALL Java_org_darwinmony_probe_Guest_run(
        JNIEnv* env,jclass,jint display,jint graphics,jint timeline){
    auto text=[&](const char* s){return env->NewStringUTF(s);};
    auto fail=[&](const char* stage,int status){
        char message[128];
        snprintf(message,sizeof message,"FAIL · %s (%d)",stage,status);
        return text(message);
    };
    malevk::Loader loader;
    if(auto r=loader.discover())return fail("target-free device discovery",r);
    if(loader.get(loader.device,"malevkAttach"))return text("FAIL · old guest library");
    X.s=display;
    timeval timeout={10,0};
    for(int s:{display,timeline})setsockopt(s,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof timeout);
    BufferHandle h{};
    h.width=257; h.height=129; h.stride=d_row(h.width*4,4); h.size=h.stride*h.height;
    h.format=12; h.usage=0x540;
    h.fd=screen_alloc(h.width,h.height,h.format,h.usage,h.stride,h.size);
    if(h.fd<0)return text("FAIL · shared target allocation");
    {
        if(auto r=loader.presentTo(h.fd,h.width,h.height,graphics))return fail("host output initialization",r);
        if(auto r=malevk::dual(loader,64,true))return fail("shader and texture upload",r);
        if(auto r=scene(loader.p,h.width,h.height,true))return fail("textured draw",r);
    }
    DMsg msg{}; msg.type=D_MALEMONY;
    if(!d_send(timeline,msg,D_HEAD,nullptr,0)||!malemony::ready(timeline))
        return text("PASS · remote Vulkan submit\nFAIL · timeline startup");
    X.male=timeline;
    timeval unlimited{};
    setsockopt(display,SOL_SOCKET,SO_RCVTIMEO,&unlimited,sizeof unlimited);
    if(RegHotPlugCallback(nullptr,nullptr)!=OK)return text("FAIL · display handshake");
    if(SetDisplayClientBuffer(0,h,-1)!=OK)return text("FAIL · bind frame");
    int fd=-1;
    if(Commit(0,fd)!=OK || fd<0)return text("FAIL · commit");
    bool ok=signaled(fd,5000);
    close(fd);
    close(h.fd);
    return text(ok?"PASS · device created before target allocation\nPASS · sets 1 and 3 · bindings 7 and 17\nPASS · varying 5 + split push constants\nPASS · composer release fence":"FAIL · presentation timeout");
}
