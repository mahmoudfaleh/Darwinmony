// Early render_service crashes can precede faultloggerd. Report only the
// executable basename and module offsets. No heap data or full memory map.
static u64 read_hex(char*& p){
    u64 value=0;
    while((*p>='0'&&*p<='9')||(*p>='a'&&*p<='f')){
        value=value*16+(*p<='9'?*p-'0':*p-'a'+10);p++;
    }
    return value;
}
static void render_location(const char* label,u64 address){
    if(address<4096){say("render_service %s near null +%x\n",label,address);return;}
    i64 fd=sc(N_openat,-100,(u64)"/proc/self/maps",02000000);
    if(fd<0)return;
    char block[2048],line[512];
    u32 used=0;
    for(int k=0;k<4096;k++){
        i64 n=sc(N_read,fd,(u64)block,sizeof block);
        if(n<=0)break;
        for(i64 i=0;i<n;i++){
            if(block[i]!='\n'){
                if(used<sizeof(line)-1)line[used++]=block[i];
                continue;
            }
            line[used]=0;used=0;
            char* p=line;
            u64 start=read_hex(p);
            if(*p++!='-')continue;
            u64 end=read_hex(p);
            if(address<start||address>=end)continue;
            while(*p==' ')p++;
            while(*p&&*p!=' ')p++;
            while(*p==' ')p++;
            u64 offset=read_hex(p);
            const char* name="[anonymous]";
            for(;*p;p++)if(*p=='/')name=p+1;
            say("render_service %s %s+%x\n",label,name,offset+address-start);
            sc(N_close,fd);return;
        }
    }
    sc(N_close,fd);
    say("render_service %s unmapped\n",label);
}
static void report_render_fault(Info* info,Uc* u){
    say("render_service SIGSEGV code=%d null-page=%d\n",(u64)info->code,(u64)(info->addr<4096));
    if(!u->pc)say("render_service null call first argument zero=%d\n",(u64)(u->x[0]==0));
    render_location("pc",u->pc);
    render_location("caller",u->x[30]&0x0000fffffffffffful);
}
static void render_fault(int sig,Info* info,Uc* u){
    report_render_fault(info,u);
    // SA_RESETHAND restored the default disposition on entry.
    sc(N_tgkill,(u64)sc(N_getpid),(u64)sc(N_gettid),(u64)sig);
}
// A firmware fault reporter can replace our early handler after exec.
// Keep its action flags, signal mask, restorer and original ucontext. Give
// each distinct callback a stable trampoline so a concurrent replacement
// never redirects an already delivered signal to the wrong handler.
static bool watching_renderer;
using RenderHandler=void(*)(int,Info*,Uc*);
static RenderHandler callbacks[8];
template<int I> static void forward_render_fault(int sig,Info* info,Uc* u){
    auto next=__atomic_load_n(&callbacks[I],__ATOMIC_ACQUIRE);
    if(info->code>0)report_render_fault(info,u);
    next(sig,info,u);
}
static const RenderHandler wrappers[]={
    forward_render_fault<0>,forward_render_fault<1>,forward_render_fault<2>,forward_render_fault<3>,
    forward_render_fault<4>,forward_render_fault<5>,forward_render_fault<6>,forward_render_fault<7>
};
i64 renderer_action(u64 input,u64 output,u64 bytes,u64 keep){
    if(bytes!=8)return -22;
    Ksa a{};
    if(input){
        memcpy(&a,(void*)input,sizeof a);
        a.mask&=~keep;
        if(watching_renderer&&(a.flags&4)&&(u64)a.h>1){
            auto handler=(RenderHandler)a.h;
            for(int i=0;i<8;i++){
                RenderHandler empty=nullptr;
                if(__atomic_compare_exchange_n(&callbacks[i],&empty,handler,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)
                   ||empty==handler){
                    a.h=(void*)wrappers[i];
                    if(!empty)say("render_service tracking guest SIGSEGV handler\n");
                    break;
                }
            }
        }
    }
    i64 result=sc(N_sigaction,11,input?(u64)&a:0,output,bytes);
    if(!result&&output&&watching_renderer){
        auto old=(Ksa*)output;
        if(old->h==(void*)render_fault)*old={};
        else for(int i=0;i<8;i++)if(old->h==(void*)wrappers[i]){
            old->h=(void*)__atomic_load_n(&callbacks[i],__ATOMIC_ACQUIRE);
            break;
        }
    }
    return result;
}
void watch_renderer(){
    Ksa old{};
    if(sc(N_sigaction,11,0,(u64)&old,8)||old.h)return;
    Ksa action={(void*)render_fault,0x4|0x80000000ul|0x04000000,(void*)rt_sigreturn,0};
    watching_renderer=!sc(N_sigaction,11,(u64)&action,0,8);
    say("render_service entered guest runtime\n");
}

// Frame records are pairs of previous FP and saved LR. Only report
// executable names and offsets. Bound the walk and never dereference
// untrusted frame addresses in the runtime.
void renderer_abort(u64 frame){
    static bool reported;
    if(!watching_renderer||__atomic_exchange_n(&reported,true,__ATOMIC_RELAXED))return;
    say("render_service SIGABRT requested\n");
    for(int n=0;n<12&&frame>=4096&&!(frame&15);n++){
        u64 pair[2];
        if(!kread(frame,pair,sizeof pair))break;
        u64 address=pair[1]&0x0000fffffffffffful;
        if(address>=4096)render_location("abort frame",address);
        if(pair[0]<=frame||pair[0]-frame>(1ul<<20))break;
        frame=pair[0];
    }
}
