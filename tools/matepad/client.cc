#include "../../drivers/display/composer.cc"
#include <android/hardware_buffer.h>
#include <jni.h>

extern "C" void* test_host(void*);
extern "C" AHardwareBuffer* test_buffer(u64);
extern "C" bool test_visible();
extern "C" int HiLogPrint(int,int,unsigned,const char*,const char*,...){ return 0; }
extern "C" void Java_moe_n4tsu_ash_Main_surface(void*,void*,void*,int,int,int,int,int,int,int);
extern "C" JNIEXPORT void JNICALL Java_org_darwinmony_probe_Check_attach(JNIEnv* env,jclass,jobject surface,jint w,jint h){
    Java_moe_n4tsu_ash_Main_surface(env,nullptr,surface,w,h,60,320,257,129,0);
}

static int connect_host(){
    int pair[2];
    if(socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,pair))return -1;
    pthread_t t;
    if(pthread_create(&t,nullptr,test_host,(void*)(long)pair[1])){
        close(pair[0]); close(pair[1]); return -1;
    }
    pthread_detach(t);
    timeval timeout={5,0};
    setsockopt(pair[0],SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof timeout);
    return pair[0];
}

static BufferHandle h{};
extern "C" AHardwareBuffer* allocate_screen(){
    X.s=connect_host();
    if(X.s<0)return nullptr;
    h.width=257; h.height=129; h.stride=d_row(h.width*4,4); h.size=h.stride*h.height;
    h.format=12; h.usage=0x540;
    h.fd=screen_alloc(h.width,h.height,h.format,h.usage,h.stride,h.size);
    NB nb{};
    if(!nb_from(&h,&nb))return nullptr;
    auto buffer=test_buffer(nb.off);
    if(buffer)AHardwareBuffer_acquire(buffer);
    return buffer;
}
static bool signaled(int fd,int ms) {
    pollfd p{fd,POLLIN,0};
    return fd>=0 && poll(&p,1,ms)==1 && p.revents==POLLIN;
}
extern "C" const char* test_composer(){
    int s=connect_host();
    DMsg msg{}; msg.type=D_MALEMONY;
    if(s<0 || !d_send(s,msg,D_HEAD,nullptr,0) || !malemony::ready(s)){
        if(s>=0)close(s);
        return "FAIL · Maleoon timeline startup";
    }
    X.male=s;
    timeval unlimited{};
    setsockopt(X.s,SOL_SOCKET,SO_RCVTIMEO,&unlimited,sizeof unlimited);
    if(RegHotPlugCallback(nullptr,nullptr)!=OK)return "FAIL · display handshake";
    if(SetDisplayClientBuffer(0,h,-1)!=OK)return "FAIL · bind frame";
    int fd=-1;
    if(Commit(0,fd)!=OK || fd<0)return "FAIL · commit or fence export";
    bool ok=signaled(fd,4000);
    close(fd);
    if(!ok)return "FAIL · frame completion timeout";
    if(!test_visible())return "FAIL · no visible layer";
    for(u64 i=2;i<98;i+=3){
        int a=seq_fd(i),b=seq_fd(i),c=seq_fd(i+1),d=seq_fd(i+2);
        if(a<0||b<0||c<0||d<0)return "FAIL · pending fence export";
        bool early=signaled(a,0)||signaled(b,0)||signaled(c,0)||signaled(d,0);
        close(a);
        seq_done(i+1);
        ok=signaled(b,2000)&&signaled(c,2000)&&!signaled(d,0);
        seq_done(i+2);
        ok=ok&&signaled(d,2000);
        close(b); close(c); close(d);
        if(early||!ok)return "FAIL · release ordering";
    }
    return "PASS · composer commit + visible layer\nPASS · 96 ordered release fences";
}
