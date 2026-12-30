#pragma once
#include "link.h"
namespace wsi {
struct Region { void* rects; int count; };
struct Surface {
    void* window{};
    void* library{};
    int (*ref)(void*),(*unref)(void*);
    int (*option)(void*,int,...);
    int (*request)(void*,void**,int*);
    int (*flush)(void*,void*,int,Region);
    int (*abortBuffer)(void*,void*);
    BufferHandle* (*handle)(void*);
    bool open(void* w){
        library=dlopen("libnative_window.so",RTLD_NOW|RTLD_LOCAL);
        if(!library)library=dlopen("libsurface.z.so",RTLD_NOW|RTLD_LOCAL);
        if(!library)return false;
#define LOAD(f,s) if(!(f=(decltype(f))dlsym(library,"OH_NativeWindow_" #s)))return false
        LOAD(ref,NativeObjectReference);
        LOAD(unref,NativeObjectUnreference);
        LOAD(option,NativeWindowHandleOpt);
        LOAD(request,NativeWindowRequestBuffer);
        LOAD(flush,NativeWindowFlushBuffer);
        LOAD(abortBuffer,NativeWindowAbortBuffer);
        LOAD(handle,GetBufferHandleFromNative);
#undef LOAD
        if(ref(w))return false;
        window=w;
        return true;
    }
    ~Surface(){if(window)unref(window);if(library)dlclose(library);}
};
static bool ready(int fd){
    if(fd<0)return true;
    pollfd p{fd,POLLIN,0};
    int r;
    do r=poll(&p,1,10000);while(r<0&&errno==EINTR);
    close(fd);
    return r>0&&(p.revents&POLLIN);
}
}
