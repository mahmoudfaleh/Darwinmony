// Host simulation of the guest's arm64 rt_sigaction ABI.
#include <cassert>
#include <cstring>
using u64=unsigned long;
using i64=long;
using u32=unsigned;
struct Info { int code; u64 addr; };
struct Uc { u64 pc,x[31]; };
struct Ksa { void* h; u64 flags; void* rest; u64 mask; };
enum { N_sigaction,N_openat,N_read,N_close,N_tgkill,N_getpid,N_gettid };
static Ksa kernel;
static int reports,first,second;
static void rt_sigreturn(){}
static void say(const char* text,...){if(strstr(text,"SIGSEGV code"))reports++;}
static i64 sc(int nr,u64 sig=0,u64 in=0,u64 out=0,u64 bytes=0){
    assert(nr==N_sigaction&&sig==11&&bytes==8);
    if(out)*(Ksa*)out=kernel;
    if(in)kernel=*(Ksa*)in;
    return 0;
}
#include "../runtime/render-fault.h"
static void a(int sig,Info* i,Uc* u){assert(sig==11&&i->code==1&&u->pc==4);first++;}
static void b(int,Info*,Uc*){second++;}
int main(){
    Ksa old{},action{(void*)a,0x80000004,(void*)rt_sigreturn,7};
    assert(!renderer_action((u64)&action,0,8,2)&&kernel.h==(void*)a);
    kernel={};
    watch_renderer();
    assert(!renderer_action((u64)&action,(u64)&old,8,2)&&!old.h);
    assert(kernel.h!=action.h&&kernel.flags==action.flags&&kernel.mask==5&&kernel.rest==action.rest);
    auto pending=(RenderHandler)kernel.h;
    action.h=(void*)b;
    assert(!renderer_action((u64)&action,(u64)&old,8,2)&&old.h==(void*)a);
    Info info{1,0};
    Uc u{4,{}};
    pending(11,&info,&u);
    ((RenderHandler)kernel.h)(11,&info,&u);
    assert(first==1&&second==1&&reports==2);
    assert(!renderer_action(0,(u64)&old,8,2)&&old.h==(void*)b);
    action={};
    assert(!renderer_action((u64)&action,0,8,2)&&!kernel.h);
}
