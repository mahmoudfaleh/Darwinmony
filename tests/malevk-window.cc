// Minimal native_window ABI stand-in. Only the buffer descriptor crosses IPC.
#define SYSTEM_NEW
#include "link.h"
#include <stdarg.h>
#include <cassert>
static BufferHandle buffer{};
static bool pending;
static int refs;
struct Region {void* rects;int n;};
EXPORT int OH_NativeWindow_NativeObjectReference(void*){refs++;return 0;}
EXPORT int OH_NativeWindow_NativeObjectUnreference(void*){assert(refs&&!pending);refs--;return 0;}
EXPORT int OH_NativeWindow_NativeWindowHandleOpt(void*,int op,...){
    va_list args;va_start(args,op);
    if(op==0){buffer.width=va_arg(args,int);buffer.height=va_arg(args,int);}
    else if(op==3)buffer.format=va_arg(args,int);
    else if(op==5)buffer.usage=va_arg(args,u64);
    else assert(false);
    va_end(args);return 0;
}
EXPORT int OH_NativeWindow_NativeWindowRequestBuffer(void* window,void** out,int* fd){
    assert(refs&&!pending&&buffer.format==12&&(buffer.usage==0x308||buffer.usage==0x502));
    buffer.stride=buffer.width*4+64;buffer.size=buffer.stride*buffer.height;
    buffer.fd=*(int*)window;pending=true;
    *out=&buffer;*fd=-1;return 0;
}
EXPORT BufferHandle* OH_NativeWindow_GetBufferHandleFromNative(void* p){
    assert(pending&&p==&buffer);return &buffer;
}
EXPORT int OH_NativeWindow_NativeWindowFlushBuffer(void*,void* p,int fd,Region){
    assert(pending&&p==&buffer&&fd==-1);pending=false;return 0;
}
EXPORT int OH_NativeWindow_NativeWindowAbortBuffer(void*,void* p){
    assert(pending&&p==&buffer);pending=false;return 0;
}
