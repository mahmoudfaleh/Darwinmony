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
static void render_fault(int sig,Info* info,Uc* u){
    say("render_service SIGSEGV code=%d null-page=%d\n",(u64)info->code,(u64)(info->addr<4096));
    render_location("pc",u->pc);
    render_location("caller",u->x[30]&0x0000fffffffffffful);
    // SA_RESETHAND restored the default disposition on entry.
    sc(N_tgkill,(u64)sc(N_getpid),(u64)sc(N_gettid),(u64)sig);
}
void watch_renderer(){
    Ksa old{};
    if(sc(N_sigaction,11,0,(u64)&old,8)||old.h)return;
    Ksa action={(void*)render_fault,0x4|0x80000000ul|0x04000000,(void*)rt_sigreturn,0};
    sc(N_sigaction,11,(u64)&action,0,8);
    say("render_service entered guest runtime\n");
}
