// Native Apple silicon backend for Droidmony's ARM64 entry ABI.
// Trusted position-independent probes only. This process is NOT a sandbox.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <cerrno>
#include <fcntl.h>
#include <dlfcn.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <libkern/OSCacheControl.h>
using u8=unsigned char;
using u16=unsigned short;
using u32=unsigned;
using u64=unsigned long;
using i64=long;
#include "../../runtime/images.h"

extern "C" void rt_entry();
extern "C" [[noreturn]] void rt_jump(u64,u64);
static_assert(sizeof(Eh)==64 && sizeof(Ph)==56);
constexpr u64 limit=64UL<<20;
[[noreturn]] static void fail(const char *what){
    fprintf(stderr,"msh-darwin: %s\n",what);
    exit(126);
}
static bool inside(u64 off,u64 size,u64 end){return off<=end && size<=end-off;}
static u64 up(u64 n,u64 align){return (n+align-1)&~(align-1);}
static i64 result(i64 n){
    if(n>=0)return n;
    switch(errno){
        case EAGAIN:return -11;
        case ENOSYS:return -38;
        case EPIPE:return -32;
        case EINTR:return -4;
        case EBADF:return -9;
        case EFAULT:return -14;
        default:return -5;
    }
}
extern "C" i64 rt_sys(u64 *x){
    switch(x[8]){
        case 63:return x[0]==0?result(read(0,(void*)x[1],x[2])):-9;
        case 64:return x[0]==1||x[0]==2?result(write(x[0],(void*)x[1],x[2])):-9;
        case 93:case 94:_exit(x[0]&255);
        case 113:{
            if(x[0]>1)return -22;
            timespec t;
            if(clock_gettime(x[0]?CLOCK_MONOTONIC:CLOCK_REALTIME,&t))return result(-1);
            memcpy((void*)x[1],&t,sizeof t);
            return 0;
        }
        case 172:return getpid();
        case 173:return getppid();
        case 174:case 175:case 176:case 177:return 0;
        case 278:
            if(x[2]&~3UL)return -22;
            arc4random_buf((void*)x[0],x[1]);return x[1];
        default:return -38;
    }
}

// Mirror Firmware.library's stubs. Darwin cannot pass any Linux svc through.
static u32 branch(u64 from,u64 to,bool link=false){
    i64 delta=i64(to)-i64(from);
    if(delta%4 || delta<-(1L<<27) || delta>=(1L<<27))fail("branch range");
    return (link?0x94000000:0x14000000)|((delta>>2)&0x3ffffff);
}
static Img load(const char *path){
    int fd=open(path,O_RDONLY);
    struct stat st;
    if(fd<0 || fstat(fd,&st) || !S_ISREG(st.st_mode) ||
       st.st_size<off_t(sizeof(Eh)) || st.st_size>off_t(limit))fail("invalid file");
    std::vector<u8> data(st.st_size);
    if(read(fd,data.data(),data.size())!=st.st_size)fail("short read");
    close(fd);
    Eh e;
    memcpy(&e,data.data(),sizeof e);
    if(memcmp(e.id,"\177ELF\2\1\1",7) || e.mach!=183 || e.type!=3 ||
       e.phsize!=sizeof(Ph) || !e.phnum || e.phnum>128 ||
       !inside(e.phoff,e.phnum*sizeof(Ph),data.size()))fail("expected ARM64 PIE");
    std::vector<Ph> headers(e.phnum);
    memcpy(headers.data(),data.data()+e.phoff,e.phnum*sizeof(Ph));
    u64 page=getpagesize(),end=0,sites=0,phdr=0;
    u64 rela=0,bytes=0,stride=0,jmp=0,pltBytes=0,pltKind=0;
    u64 strings=0,strSize=0,symbols=0,syment=0;
    std::vector<u64> needed;
    bool executable=false;
    for(auto &p:headers){
        if(p.type==3 || p.type==7)fail("interpreter or TLS not supported");
        if(p.type==2){
            if(!inside(p.off,p.fsz,data.size())||p.fsz%16)fail("invalid dynamic table");
            for(u64 i=0;i<p.fsz;i+=16){
                u64 tag,val; memcpy(&tag,data.data()+p.off+i,8);
                memcpy(&val,data.data()+p.off+i+8,8);
                if(!tag)break;
                if(tag==7)rela=val;
                if(tag==8)bytes=val;
                if(tag==9)stride=val;
                switch(tag){
                    case 1:needed.push_back(val);break;
                    case 2:pltBytes=val;break;
                    case 5:strings=val;break;
                    case 6:symbols=val;break;
                    case 10:strSize=val;break;
                    case 11:syment=val;break;
                    case 20:pltKind=val;break;
                    case 23:jmp=val;break;
                    case 17:case 36:fail("unsupported relocation format");
                }
            }
        }
        if(p.type!=1)continue;
        if(p.fsz>p.msz || !inside(p.va,p.msz,limit) || !inside(p.off,p.fsz,data.size()) ||
           (p.flags&3)==3 || (p.flags&1 && p.va%4))fail("invalid load segment");
        if(e.phoff>=p.off && inside(e.phoff-p.off,e.phnum*sizeof(Ph),p.fsz))
            phdr=p.va+e.phoff-p.off;
        end=std::max(end,p.va+p.msz);
        if(p.flags&1){
            if(e.entry>=p.va && inside(e.entry-p.va,4,p.fsz))executable=true;
            for(u64 i=0;i+4<=p.fsz;i+=4){
                u32 op; memcpy(&op,data.data()+p.off+i,4);
                if(op==0xd4000001)sites++;
            }
        }
    }
    if(!executable || e.entry%4 || !phdr || sites>65536)fail("invalid entry or headers");
    end=up(end,page);
    u64 size=end+up(24+16*sites,page);
    auto base=(u8*)mmap(nullptr,size,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANON,-1,0);
    if(base==MAP_FAILED)fail("image allocation");
    std::vector<int> prot(size/page,-1);
    u32 common[]={0xa9bf47f0,0x58ffffb0,0xd61f0200,0xd503201f};
    *(u64*)(base+end)=(u64)rt_entry;
    memcpy(base+end+8,common,sizeof common);
    u64 stub=end+24;
    for(auto &p:headers)if(p.type==1 && p.msz){
        for(u64 i=p.va/page;i<up(p.va+p.msz,page)/page;i++){
            if(prot[i]!=-1)fail("overlapping segments on host page");
            prot[i]=(p.flags&4?PROT_READ:0)|(p.flags&2?PROT_WRITE:0)|(p.flags&1?PROT_EXEC:0);
        }
        memcpy(base+p.va,data.data()+p.off,p.fsz);
        if(!(p.flags&1))continue;
        for(u64 pc=p.va;pc+4<=p.va+p.fsz;pc+=4){
            u32 &op=*(u32*)(base+pc);
            if(op!=0xd4000001)continue;
            u32 code[]={0xa9bf7bfd,branch(stub+4,end+8,true),0xa8c17bfd,branch(stub+12,pc+4)};
            memcpy(base+stub,code,sizeof code);
            op=branch(pc,stub);
            stub+=16;
        }
    }
    // Resolve only the guest Vulkan library. Never search the host process
    // for arbitrary Linux imports, which often have incompatible ABIs.
    auto nameAt=[&](u64 offset){
        if(!inside(strings,strSize,end)||offset>=strSize)fail("bad string offset");
        auto text=(const char*)(base+strings+offset);
        if(!memchr(text,0,strSize-offset))fail("unterminated ELF name");
        return text;
    };
    void *vulkan=nullptr;
    for(auto n:needed){
        auto name=nameAt(n);
        if(strcmp(name,"libvulkan.so.1") && strcmp(name,"libvulkan.so"))
            fail("unsupported dependency");
        const char *lib=getenv("DROIDMONY_MOLTENVK");
        if(!lib)fail("set DROIDMONY_MOLTENVK for Vulkan programs");
        if(!vulkan)vulkan=dlopen(lib,RTLD_NOW|RTLD_LOCAL);
        if(!vulkan)fail(dlerror());
    }
    auto relocate=[&](u64 start,u64 length){
        if(length%24 || !inside(start,length,end))fail("invalid RELA table");
        for(u64 i=0;i<length;i+=24){
            u64 r[3]; memcpy(r,base+start+i,sizeof r);
            if(r[0]%8 || !inside(r[0],8,end) || prot[r[0]/page]<0 ||
               !(prot[r[0]/page]&PROT_WRITE))fail("invalid relocation target");
            auto &dest=*(u64*)(base+r[0]);
            if(r[1]==1027 && r[2]<end){ // R_AARCH64_RELATIVE
                dest=(u64)base+r[2];
                continue;
            }
            u32 kind=u32(r[1]);
            u64 offset=(r[1]>>32)*24;
            if((kind!=1025 && kind!=1026) || !vulkan || r[2] || syment!=24 ||
               symbols>end || !inside(offset,24,end-symbols))fail("unsupported relocation");
            u32 name; memcpy(&name,base+symbols+offset,4);
            const char *symbol=nameAt(name);
            if(strncmp(symbol,"vk",2))fail("unsupported import");
            dest=(u64)dlsym(vulkan,symbol);
            if(!dest)fail("missing Vulkan symbol");
        }
    };
    if(bytes && stride!=24)fail("invalid RELA stride");
    if(pltBytes && pltKind!=7)fail("unsupported PLT format");
    relocate(rela,bytes);
    relocate(jmp,pltBytes);
    sys_icache_invalidate(base,size);
    for(u64 i=0;i<size;i+=page){
        int flags=i>=end?PROT_READ|PROT_EXEC:std::max(0,prot[i/page]);
        if(mprotect(base+i,page,flags))fail("image page protection");
    }
    u64 b=(u64)base;
    return Img{b+e.entry,b+phdr,b,e.phnum,{}};
}
int main(int argc,char **argv){
    if(argc<2)fail("usage: msh-darwin TRUSTED-PROBE [args]");
    Img img=load(argv[1]);
    u64 page=getpagesize(),size=8UL<<20;
    auto stack=(u8*)mmap(nullptr,size,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANON,-1,0);
    if(stack==MAP_FAILED || mprotect(stack,page,PROT_NONE))fail("stack");
    u64 random=(u64)(stack+size-16);
    arc4random_buf((void*)random,16);
    std::vector<u64> v{u64(argc-1)};
    for(int i=1;i<argc;i++)v.push_back((u64)argv[i]);
    // argv terminator, empty environment, Linux auxv.
    v.insert(v.end(),{0,0,3,img.phdr,4,sizeof(Ph),5,u64(img.phnum),6,page,9,img.entry,
                      25,random,31,(u64)argv[1],0,0});
    u64 sp=(random-v.size()*8)&~15UL;
    memcpy((void*)sp,v.data(),v.size()*8);
    rt_jump(sp,img.entry);
}
