// Linux side of the msh display protocol. Pixels stay in the VM, virtio-gpu
// exposes the resulting scanout through QEMU's Cocoa window.
#define _GNU_SOURCE
#include <linux/fb.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <poll.h>
#include <fcntl.h>
#include <time.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdbool.h>
typedef struct DMsg DMsg;
typedef struct DLayer DLayer;
#include "disp.h"

typedef struct { u64 ino; u8 *data; size_t length; int w,h; u32 stride,format; } Buffer;
static Buffer buffers[1024];
static int width,height,pitch,fb,composer=-1;
static u32 *pixels;
static size_t bytes;
static u64 clock_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    return (u64)t.tv_sec*1000000000+t.tv_nsec;
}
static int reply(int s,DMsg *m,int fd) {
    struct iovec io={m,D_HEAD};
    struct msghdr msg={.msg_iov=&io,.msg_iovlen=1};
    char ctrl[CMSG_SPACE(sizeof(int))]={};
    if(fd>=0){
        msg.msg_control=ctrl;
        msg.msg_controllen=sizeof ctrl;
        struct cmsghdr *c=CMSG_FIRSTHDR(&msg);
        c->cmsg_level=SOL_SOCKET; c->cmsg_type=SCM_RIGHTS;
        c->cmsg_len=CMSG_LEN(sizeof fd);
        memcpy(CMSG_DATA(c),&fd,sizeof fd);
    }
    return sendmsg(s,&msg,MSG_NOSIGNAL|MSG_DONTWAIT);
}
static Buffer *lookup(u64 ino) {
    for(unsigned i=0;i<1024;i++) if(buffers[i].ino==ino) return &buffers[i];
    return NULL;
}
static void release(Buffer *b) {
    if(b && b->ino){ munmap(b->data,b->length); memset(b,0,sizeof *b); }
}
static void allocate(int s,DMsg *m) {
    int fd=-1;
    if(!m->size || m->size>512UL*1024*1024) goto done;
    size_t length=((m->size+4095)&~4095UL)+D_META;
    fd=memfd_create("guest pixels",MFD_CLOEXEC|MFD_ALLOW_SEALING);
    if(fd<0) goto done;
    if(ftruncate(fd,length) || fcntl(fd,F_ADD_SEALS,F_SEAL_SHRINK|F_SEAL_GROW)) goto error;
    if(m->type==D_ALLOC){
        Buffer *b=lookup(0);
        struct stat st;
        if(!b || fstat(fd,&st) || m->w<1 || m->h<1 || m->w>16384 || m->h>16384 ||
           !d_android(m->fmt) || m->stride<m->w*d_bpp(m->fmt) || (u64)m->stride*m->h>length) goto error;
        void *p=mmap(NULL,length,PROT_READ,MAP_SHARED,fd,0);
        if(p==MAP_FAILED) goto error;
        *b=(Buffer){st.st_ino,p,length,m->w,m->h,m->stride,m->fmt};
        m->seq=b->ino;
    }
    goto done;
error:
    close(fd); fd=-1;
done:
    reply(s,m,fd);
    if(fd>=0) close(fd);
}
static u32 sample(Buffer *b,int x,int y) {
    u8 *p=b->data+(size_t)y*b->stride+x*d_bpp(b->format);
    if(b->format==3){
        unsigned v=p[0]|(p[1]<<8);
        return 0xff000000u|((v>>11)*255/31)|(((v>>5)&63)*255/63<<8)|((v&31)*255/31<<16);
    }
    u32 v; memcpy(&v,p,sizeof v);
    if(b->format==34) return ((v>>2)&255)|((v>>4)&0xff00)|((v>>6)&0xff0000)|((v>>30)*85u<<24);
    return v;
}
static void paint(DLayer *l) {
    Buffer *b=(l->flags&1)?NULL:lookup(l->ino);
    if(!(l->flags&1) && (!b||!b->ino||b->format==39)) return;
    int *d=l->dst,*c=l->crop;
    if(d[2]<=0 || d[3]<=0 || !(l->alpha>0 && l->alpha<=1)) return;
    unsigned opacity=l->alpha*255;
    for(int y=0;y<height;y++){
        long dy=(long)y-d[1]; if(dy<0||dy>=d[3]) continue;
        for(int x=0;x<width;x++){
            long dx=(long)x-d[0]; if(dx<0||dx>=d[2]) continue;
            u32 v=l->color;
            if(b){
                float u=(dx+.5f)/d[2],t=(dy+.5f)/d[3],a=u;
                switch((l->flags>>2)&3){
                    case 1:u=t;t=1-a;break;
                    case 2:u=1-u;t=1-t;break;
                    case 3:u=1-t;t=a;break;
                }
                long sx=c[0]+(long)(u*c[2]),sy=c[1]+(long)(t*c[3]);
                if(sx<0||sx>=b->w||sy<0||sy>=b->h)continue;
                v=sample(b,sx,sy);
            }
            unsigned alpha=(l->flags&2)?255:v>>24;
            unsigned left=255-alpha*opacity/255;
            u32 *dst=pixels+y*pitch+x, result=0xff000000;
            for(int k=0;k<3;k++){
                unsigned fg=(v>>(8*k))&255, bg=(*dst>>(16-8*k))&255;
                unsigned value=(fg*opacity+bg*left)/255;
                result|=(value>255?255:value)<<(16-8*k);
            }
            *dst=result;
        }
    }
}
#include "metal.h"
#include "sound.h"
static int hz=60;
static int serve(int s) {
    DMsg m={};
    struct iovec io={&m,sizeof m};
    char ctrl[CMSG_SPACE((D_MAXL+1)*sizeof(int))];
    struct msghdr h={.msg_iov=&io,.msg_iovlen=1,.msg_control=ctrl,.msg_controllen=sizeof ctrl};
    ssize_t n=recvmsg(s,&h,MSG_CMSG_CLOEXEC);
    if(n<0) return 0;
    for(struct cmsghdr *c=CMSG_FIRSTHDR(&h);c;c=CMSG_NXTHDR(&h,c)){
        if(c->cmsg_level!=SOL_SOCKET||c->cmsg_type!=SCM_RIGHTS)continue;
        for(size_t i=0;i<(c->cmsg_len-CMSG_LEN(0))/sizeof(int);i++){
            int fd;memcpy(&fd,CMSG_DATA(c)+i*sizeof fd,sizeof fd);
            if(m.type==D_SHOW){struct pollfd f={fd,POLLIN,0};poll(&f,1,50);}
            close(fd);
        }
    }
    if(n<(ssize_t)D_HEAD) return 0;
    switch(m.type){
    case D_DISPLAY:
        composer=s;m.type=D_HELLO;m.w=width;m.h=height;m.hz=hz;m.dpi=width==800?160:width==1080?480:width==1920?192:width==384?171:width==896?90:width>height?160:320;
        reply(s,&m,-1);printf("Display connected %dx%d\n",width,height);break;
    case D_ALLOC:case D_PLAIN:allocate(s,&m);break;
    case D_FREE:release(lookup(m.seq));break;
    case D_AUDIO:audio_open(s,&m);break;
    case D_POWER:case D_LIGHT:break; /* Panel state notifications share the composer socket. */
    case D_SHOW:
        if(m.n>D_MAXL || n<(ssize_t)(D_HEAD+m.n*sizeof(DLayer)))return 0;
        if(port>=0){
            pthread_mutex_lock(&stream_lock);
            bool sentFrame=transmit(&m);
            pthread_mutex_unlock(&stream_lock);
            if(!sentFrame){perror("Metal stream");exit(1);}
            static int sent;
            if(!sent++)puts("First Metal submission");
            m.type=D_DONE;reply(s,&m,-1);break;
        }
        memset(pixels,0,bytes);
        for(unsigned i=0;i<m.n;i++)paint(&m.l[i]);
        if(pwrite(fb,pixels,bytes,0)!=(ssize_t)bytes)perror("scanout");
        static int first=1;
        if(first){u32 check=0; pread(fb,&check,4,0); printf("First display submission: %08x readback %08x\n",pixels[0],check);first=0;}
        m.type=D_DONE;reply(s,&m,-1);break;
    default:return 0;
    }
    return 1;
}
int main(int argc,char **argv){
    setbuf(stdout,NULL);
    struct fb_var_screeninfo v;
    struct fb_fix_screeninfo f;
    fb=open("/dev/fb0",O_RDWR);
    if(fb<0||ioctl(fb,FBIOGET_VSCREENINFO,&v)||ioctl(fb,FBIOGET_FSCREENINFO,&f)||v.bits_per_pixel!=32){perror("framebuffer");return 1;}
    width=v.xres;height=v.yres;pitch=f.line_length/4;bytes=(size_t)height*f.line_length;
    pixels=calloc(1,bytes);
    if(!pixels||pitch<width)return 1;
    if(argc==2 && !strcmp(argv[1],"test")){
        DLayer layer={.dst={0,0,width,height},.flags=3,.alpha=1,.color=0xff332211};
        paint(&layer);
        u32 readback=0;
        if(pwrite(fb,pixels,bytes,0)!=(ssize_t)bytes||pread(fb,&readback,4,0)!=4||readback!=0xff112233)return 1;
        if(!playback_test())return 1;
        puts("Audio ring readback passed");
        printf("Framebuffer readback passed %dx%d\n",width,height);
        return 0;
    }
    if(argc==2&&!strcmp(argv[1],"metal")){
        start_port();
        if(port<0){perror("Metal port");return 1;}
        hz=120;
    }
    u64 magic=0;
    int arena=open("/run/arena",O_RDONLY);
    if(read(arena,&magic,8)!=8||!magic)return 1;
    close(arena);
    struct sockaddr_un addr={.sun_family=AF_UNIX};
    snprintf(addr.sun_path+1,sizeof(addr.sun_path)-1,"m%08x%s",(unsigned)(magic>>32),MSHDISP);
    int sock=socket(AF_UNIX,SOCK_SEQPACKET,0);
    if(bind(sock,(void*)&addr,offsetof(struct sockaddr_un,sun_path)+10+strlen(MSHDISP))||listen(sock,64)){perror("display socket");return 1;}
    printf("Display listening %dx%d\n",width,height);
    struct pollfd clients[512]={{sock,POLLIN,0}};
    int count=1;
    u64 next=0;
    for(;;){
        u64 now=clock_ns();
        int requested=__atomic_load_n(&panel_hz,__ATOMIC_RELAXED);
        if(requested && hz!=requested){
            hz=requested;
            printf("Panel refresh %d Hz\n",hz);
            next=now;
        }
        if(now>=next){
            if(composer>=0){DMsg beat={.type=D_VSYNC,.seq=now};reply(composer,&beat,-1);}
            u64 interval=1000000000/hz;
            next=(now-next>=interval)?now+interval:next+interval;
        }
        struct timespec wait={0,(long)(next-now)};
        if(ppoll(clients,count,&wait,NULL)<=0)continue;
        for(int i=count-1;i>=1;i--)if(clients[i].revents && !serve(clients[i].fd)){
            if(composer==clients[i].fd)composer=-1;
            close(clients[i].fd);clients[i]=clients[--count];
        }
        if(clients[0].revents){
            int fd=accept(sock,NULL,NULL);
            if(fd>=0 && count<512)clients[count++]=(struct pollfd){fd,POLLIN,0};
            else if(fd>=0)close(fd);
        }
    }
}
