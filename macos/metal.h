// Private virtio stream. Only visible rows and a small layer description cross
// the VM boundary. Never expose the VM's address space to the viewer.
#include <linux/input.h>
#include <pthread.h>
#include <errno.h>
#include <signal.h>
static int port=-1;
static int panel_hz;
static bool send_all(const void*src,size_t n){
    const char *p=src;
    while(n){
        ssize_t w=write(port,p,n);
        if(w<0&&errno==EINTR)continue;
        if(w<=0)return false;
        n-=w;p+=w;
    }
    return true;
}
// The first full-size RGBA plane is persistent across frames. Dispatch one
// Vulkan workgroup per changed 1 KiB block. Other planes keep the raw ABI.
#define BLOCK 1024
static bool changes(Buffer *b,u32 *desc){
    static unsigned char *last,*packet;
    size_t size=(size_t)width*height*4;
    if(!packet){
        packet=malloc(4+size+size/BLOCK*4);
        last=calloc(1,size);
        if(!packet||!last)return false;
    }
    unsigned char *dst=packet+4;
    u32 groups=0;
    for(u32 i=0;i<size;i+=BLOCK){
        if(!memcmp(last+i,b->data+i,BLOCK))continue;
        u32 index=i/BLOCK;
        memcpy(dst,&index,4);
        memcpy(dst+4,b->data+i,BLOCK);
        memcpy(last+i,dst+4,BLOCK);
        dst+=4+BLOCK;
        groups++;
    }
    memcpy(packet,&groups,4);
    desc[3]=1;
    return send_all(desc,64)&&send_all(packet,dst-packet);
}
static bool transmit(DMsg*m){
    u32 header[]={0x444d3031,width,height,m->n};
    if(!send_all(header,sizeof header))return false;
    for(unsigned i=0;i<m->n;i++){
        DLayer *l=m->l+i;
        Buffer*b=(l->flags&1)?NULL:lookup(l->ino);
        if(b&&!b->ino)b=NULL;
        u32 desc[16]={l->flags,l->color,0,0};
        memcpy(desc+2,&l->alpha,4);
        memcpy(desc+4,l->dst,16);
        memcpy(desc+8,l->crop,16);
        if(b){desc[12]=b->w;desc[13]=b->h;desc[14]=b->stride;desc[15]=b->format;}
        if(i==0&&b&&b->format==12&&b->w==width&&b->h==height&&
           b->stride==width*4&&width<=4096&&height<=4096&&
           (width*height*4)%BLOCK==0){
            if(!changes(b,desc))return false;
            continue;
        }
        if(!send_all(desc,sizeof desc))return false;
        if(b&&!send_all(b->data,(size_t)b->stride*b->h))return false;
    }
    return true;
}
static void *controls(void *arg){
    int f[4];
    for(int i=0;i<4;i++){
        char path[60];
        snprintf(path,sizeof path,"/root/dev/input/event%d",i);
        f[i]=open(path,O_RDWR|O_NONBLOCK);
    }
    for(;;){
        int32_t command[4];
        size_t pos=0;
        while(pos<sizeof command){
            ssize_t n=read(port,((char*)command)+pos,sizeof command-pos);
            if(n<0&&errno==EINTR)continue;
            if(n<=0)return NULL;
            pos+=n;
        }
        int index=command[0];
        // Negative device IDs are control packets, never Linux input.
        if(index==-1 && command[1]==1 && command[2]>=1 && command[2]<=120){
            __atomic_store_n(&panel_hz,command[2],__ATOMIC_RELAXED);
            continue;
        }
        if(index<0||index>3||f[index]<0)continue;
        struct timespec t;
        clock_gettime(CLOCK_MONOTONIC,&t);
        struct input_event e={{t.tv_sec,t.tv_nsec/1000},command[1],command[2],command[3]};
        if(write(f[index],&e,sizeof e)<0&&errno!=EAGAIN)perror("input");
    }
}
static void start_port(void){
    port=open("/dev/vport0p1",O_RDWR|O_CLOEXEC);
    if(port<0)return;
    signal(SIGPIPE,SIG_IGN);
    pthread_t thread;
    pthread_create(&thread,NULL,controls,NULL);
    puts("Metal stream connected");
}
