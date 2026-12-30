// Mac playback endpoint for Droidmony's protocol/pcm.h. The same virtio port
// carries bounded PCM packets between complete display messages.
#include <linux/futex.h>
#include <sys/syscall.h>
static pthread_mutex_t stream_lock=PTHREAD_MUTEX_INITIALIZER;
typedef struct {
    struct DRing *ring;
    u32 rate,format,stride,capacity;
    int socket;
} Output;
static void *playback(void *arg){
    Output *a=arg;
    struct DRing *r=a->ring;
    const u32 quantum=a->rate/100;
    u32 read=0,skips=0;
    struct pollfd socket={a->socket,POLLHUP,0};
    while(poll(&socket,1,0)==0){
        u32 sequence=__atomic_load_n(&r->skips,__ATOMIC_ACQUIRE);
        if(sequence!=skips){
            skips=sequence;
            u32 skip=r->skip;
            if((int32_t)(skip-read)>0)read=skip;
        }
        u32 available=__atomic_load_n(&r->wr,__ATOMIC_ACQUIRE)-read;
        if(available>a->capacity)break;
        if(!available){ usleep(5000);continue; }
        u32 n=available>quantum?quantum:available;
        u32 off=read%a->capacity;
        if(n>a->capacity-off)n=a->capacity-off;
        u32 header[]={0x444d4131,a->rate,a->format,n*a->stride};
        pthread_mutex_lock(&stream_lock);
        bool ok=send_all(header,sizeof header)&&send_all((u8*)r+4096+off*a->stride,n*a->stride);
        pthread_mutex_unlock(&stream_lock);
        if(!ok)break;
        read+=n;
        __atomic_store_n(&r->rd,read,__ATOMIC_RELEASE);
        __atomic_add_fetch(&r->tick,1,__ATOMIC_RELEASE);
        syscall(SYS_futex,&r->tick,FUTEX_WAKE,1,0,0,0);
        usleep((u64)n*1000000/a->rate);
    }
    __atomic_store_n(&r->dead,1,__ATOMIC_RELEASE);
    munmap(r,4096+a->capacity*a->stride);
    close(a->socket);free(a);
    return NULL;
}
static void audio_open(int s,DMsg*m){
    int fd=-1;
    Output *a=NULL;
    u32 bytes=m->fmt==1?2:m->fmt==3?3:4;
    m->size=0;
    if(port<0||m->w<8000||m->w>192000||m->h<1||m->h>8||
       m->fmt<1||m->fmt>4||m->stride!=bytes*m->h)goto fail;
    u32 cap=1024;
    while(cap<(u32)m->w/4)cap*=2;
    size_t len=4096+cap*m->stride;
    a=calloc(1,sizeof *a);
    if(!a)goto fail;
    a->socket=dup(s);
    if(a->socket<0)goto fail;
    fd=memfd_create("Droidmony PCM",MFD_CLOEXEC|MFD_ALLOW_SEALING);
    if(fd<0||ftruncate(fd,len)||fcntl(fd,F_ADD_SEALS,F_SEAL_SHRINK|F_SEAL_GROW))goto fail;
    a->ring=mmap(NULL,len,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);
    if(a->ring==MAP_FAILED)goto fail;
    a->rate=m->w;a->stride=m->stride;a->format=m->fmt|(m->h<<8);
    a->capacity=a->ring->cap=cap;
    a->ring->fill=3*(a->rate/50);
    pthread_t thread;
    if(pthread_create(&thread,NULL,playback,a)){
        munmap(a->ring,len);goto fail;
    }
    pthread_detach(thread);
    m->size=len;
    printf("Playback stream %d Hz %d channels format %u\n",m->w,m->h,m->fmt);
    reply(s,m,fd);close(fd);return;
fail:
    if(a){if(a->socket>=0)close(a->socket);free(a);}
    if(fd>=0)close(fd);
    reply(s,m,-1);
}

// Exercise the same fd transfer, ring consumer and output packet used by the
// guest driver without sending test samples to the speakers.
static bool playback_test(void){
    int endpoints[2],wire[2];
    if(socketpair(AF_UNIX,SOCK_SEQPACKET,0,endpoints)||socketpair(AF_UNIX,SOCK_STREAM,0,wire))return false;
    port=wire[0];
    DMsg m={.type=D_AUDIO,.w=48000,.h=2,.fmt=1,.stride=4,.n=960};
    audio_open(endpoints[0],&m);
    struct iovec iov={&m,D_HEAD};
    char control[CMSG_SPACE(sizeof(int))];
    struct msghdr msg={.msg_iov=&iov,.msg_iovlen=1,.msg_control=control,.msg_controllen=sizeof control};
    if(recvmsg(endpoints[1],&msg,0)!=D_HEAD||!m.size||!CMSG_FIRSTHDR(&msg))return false;
    int fd;
    memcpy(&fd,CMSG_DATA(CMSG_FIRSTHDR(&msg)),4);
    struct DRing*r=mmap(NULL,m.size,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);
    if(r==MAP_FAILED)return false;
    u32 sample=0x4000c000;
    memcpy((u8*)r+4096,&sample,4);
    __atomic_store_n(&r->wr,1,__ATOMIC_RELEASE);
    struct pollfd check={wire[1],POLLIN,0};
    u32 packet[5]={};
    bool ok=poll(&check,1,2000)>0&&recv(wire[1],packet,sizeof packet,MSG_WAITALL)==sizeof packet&&
        packet[0]==0x444d4131&&packet[1]==48000&&packet[2]==0x201&&packet[3]==4&&packet[4]==sample;
    close(endpoints[1]);close(endpoints[0]);close(fd);
    munmap(r,m.size);close(wire[1]);close(wire[0]);
    return ok;
}
