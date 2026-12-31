// Host-only exercise of the real screen lock, layer cache and reattach path.
// Android transaction calls are replaced by a recorder.
#include "../native/screen.cc"
static int binds,releases,applies;
extern "C" {
int __android_log_print(int,const char*,const char*,...){return 0;}
void AHardwareBuffer_release(AHB*){releases++;}
Win* ANativeWindow_fromSurface(void*,void* s){return (Win*)s;}
void ANativeWindow_release(Win*){}
SC* ASurfaceControl_createFromWindow(Win* w,const char*){return (SC*)w;}
SC* ASurfaceControl_create(SC* s,const char*){return s;}
void ASurfaceControl_acquire(SC*){}
void ASurfaceControl_release(SC*){}
Tx* ASurfaceTransaction_create(){return (Tx*)1;}
void ASurfaceTransaction_delete(Tx*){}
void ASurfaceTransaction_apply(Tx*){applies++;}
void ASurfaceTransaction_setBuffer(Tx*,SC*,AHB* b,int fd){
    if(b){if(fd!=-1)__builtin_trap();binds++;}
}
void ASurfaceTransaction_setVisibility(Tx*,SC*,signed char){}
void ASurfaceTransaction_setDesiredPresentTime(Tx*,long){}
void ASurfaceTransaction_setZOrder(Tx*,SC*,int){}
void ASurfaceTransaction_setGeometry(Tx*,SC*,const ARect&,const ARect&,int){}
void ASurfaceTransaction_setBufferAlpha(Tx*,SC*,float){}
void ASurfaceTransaction_setBufferTransparency(Tx*,SC*,signed char){}
void ASurfaceTransaction_setColor(Tx*,SC*,float,float,float,float,int){}
void ASurfaceTransaction_setOnComplete(Tx*,void*,void(*)(void*,Stats*)){}
void ASurfaceTransaction_setFrameRate(Tx*,SC*,float,signed char){}
void ASurfaceTransaction_reparent(Tx*,SC*,SC*){}
void ASurfaceTransaction_setCrop(Tx*,SC*,const ARect&){}
int ASurfaceTransactionStats_getPreviousReleaseFenceFd(Stats*,SC*){return -1;}
}
static void surface(void* window){
    Java_moe_n4tsu_ash_Main_surface(nullptr,nullptr,window,1280,720,144,320,1280,720,0);
}
int main(){
    W=1280;H=720;
    auto b=new Buf{1,(AHB*)1,1280,720,0,false,nullptr};
    bufs[1]=b;nbuf=1;
    DMsg frame{};frame.n=1;frame.type=D_SHOW;
    auto& l=frame.l[0];l.ino=1;l.alpha=1;l.fence=-1;
    l.dst[2]=l.crop[2]=1280;l.dst[3]=l.crop[3]=720;
    show(frame,nullptr,0);
    if(frames||!pending.count||b->pins!=1||binds)return 1;
    buf_drop(1,0,true);
    surface((void*)1);
    if(!restored||pending.count||frames!=1||binds!=1||b->pins!=1||!applies)return 2;
    surface(nullptr);
    if(releases||b->pins!=1)return 3;
    surface((void*)2);
    if(binds!=2||frames!=1||b->pins!=1)return 4;
    surface(nullptr);
    frame.n=0;show(frame,nullptr,0);
    if(releases!=1||pending.count||nbuf||now_n)return 5;
    return 0;
}
