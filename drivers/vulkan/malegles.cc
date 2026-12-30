// Opt-in offscreen GLES transport. Keep EGL/GLES from Mesa installed for
// firmware needing extensions this small client does not implement.
#include "link.h"
#include "malegles.h"
#include "malemony-window.h"
namespace {
using namespace malegles;
struct Client {
    int fd;
    u32 width,height;
    wsi::Surface* surface;
    u32 error;
    const u8* array;
    u32 components,stride;
    bool enabled;
    Packet p;
    Reply r;
    u32 call(Op op,u32 a=0,u32 b=0,u32 c=0,u32 d=0,u32 bytes=0){
        p.op=op;p.args[0]=a;p.args[1]=b;p.args[2]=c;p.args[3]=d;p.length=bytes;
        ssize_t n;
        do n=send(fd,&p,p.bytes(),MSG_NOSIGNAL);while(n<0&&errno==EINTR);
        if(n==p.bytes()){
            do n=recv(fd,&r,sizeof r,MSG_TRUNC);while(n<0&&errno==EINTR);
            if(n>=12&&n<=ssize_t(sizeof r)&&n==12+r.length){
                if(!error)error=r.error;
                return r.result;
            }
        }
        r.length=0;error=0x0507;return 0;
    }
};
thread_local Client* current;
}
EXPORT void maleglesClose(){
    if(current){delete current->surface;close(current->fd);free(current);current=nullptr;}
}
EXPORT int maleglesOpen(u32 width,u32 height){
    if(current||!width||!height||width>4096||height>4096)return 0;
    int s=d_connect();
    if(s<0)return 0;
    timeval timeout={5,0};
    setsockopt(s,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof timeout);
    setsockopt(s,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof timeout);
    DMsg hello{};hello.type=D_MALEMONY_GLES;hello.w=width;hello.h=height;
    u32 ok=0;
    if(!d_send(s,hello,D_HEAD,nullptr,0)||recv(s,&ok,4,MSG_TRUNC)!=4||ok!=1){close(s);return 0;}
    current=(Client*)calloc(1,sizeof(Client));
    if(!current){close(s);return 0;}
    current->fd=s;current->width=width;current->height=height;return 1;
}
EXPORT u32 glGetError(){
    if(!current)return 0x0502;
    auto e=current->error;current->error=0;return e;
}
EXPORT void glClearColor(float r,float g,float b,float a){
    if(!current)return;
    float values[]={r,g,b,a};u32 bits[4];memcpy(bits,values,16);
    current->call(ClearColor,bits[0],bits[1],bits[2],bits[3]);
}
EXPORT void glClear(u32 mask){if(current)current->call(Clear,mask);}
EXPORT void glViewport(int x,int y,int w,int h){if(current)current->call(Viewport,x,y,w,h);}
EXPORT u32 glCreateShader(u32 type){return current?current->call(NewShader,type):0;}
EXPORT void glShaderSource(u32 id,int count,const char*const* src,const int* len){
    if(!current)return;
    u32 size=0;
    for(int i=0;i<count;i++){
        size_t n=len&&len[i]>=0?size_t(len[i]):strlen(src[i]);
        if(n>MaxPayload-size){current->error=0x0501;return;}
        memcpy(current->p.data+size,src[i],n);size+=n;
    }
    current->call(Source,id,0,0,0,size);
}
EXPORT void glCompileShader(u32 id){if(current)current->call(Compile,id);}
EXPORT void glGetShaderiv(u32 id,u32 key,int* out){
    if(!current)return;
    if(key!=0x8b81){current->error=0x0500;return;}
    *out=current->call(ShaderStatus,id);
}
EXPORT u32 glCreateProgram(){return current?current->call(NewProgram):0;}
EXPORT void glAttachShader(u32 p,u32 shader){if(current)current->call(Attach,p,shader);}
EXPORT void glBindAttribLocation(u32 p,u32 loc,const char* name){
    if(!current)return;
    size_t n=strlen(name)+1;
    if(n>256){current->error=0x0501;return;}
    memcpy(current->p.data,name,n);current->call(BindAttribute,p,loc,0,0,n);
}
EXPORT void glLinkProgram(u32 id){if(current)current->call(Link,id);}
EXPORT void glGetProgramiv(u32 id,u32 key,int* out){
    if(!current)return;
    if(key!=0x8b82){current->error=0x0500;return;}
    *out=current->call(ProgramStatus,id);
}
EXPORT void glUseProgram(u32 id){if(current)current->call(Use,id);}
EXPORT void glVertexAttribPointer(u32 loc,int n,u32 type,u8 normalized,int stride,const void* data){
    if(!current)return;
    if(loc||n<2||n>4||type!=0x1406||normalized||stride<0||stride>65536){current->error=0x0501;return;}
    current->components=n;current->stride=stride?stride:n*4;current->array=(const u8*)data;
}
EXPORT void glEnableVertexAttribArray(u32 loc){
    if(!current)return;
    if(loc)current->error=0x0501;else current->enabled=true;
}
EXPORT void glDrawArrays(u32 mode,int first,int count){
    if(!current||!count)return;
    auto& c=*current;
    if(!c.enabled||!c.array||first<0||count<0||count>8192||mode>6||
       u32(count)*c.components*4>MaxPayload){c.error=0x0501;return;}
    for(int i=0;i<count;i++)memcpy(c.p.data+i*c.components*4,c.array+(size_t(first)+i)*c.stride,c.components*4);
    c.call(Draw,mode,c.components,count,0,count*c.components*4);
}
EXPORT void glReadPixels(int x,int y,int w,int h,u32 format,u32 type,void* out){
    if(!current||!w||!h)return;
    if(format!=0x1908||type!=0x1401||x<0||y<0||w<0||h<0||w>4096||h>4096||
       x>4096-w||y>4096-h){current->error=0x0501;return;}
    for(int row=0;row<h;){
        int lines=MaxPayload/(4*w);
        if(lines>h-row)lines=h-row;
        current->call(Read,x,y+row,w,lines);
        if(current->r.length!=u32(w*lines*4)){current->error=0x0502;return;}
        memcpy((u8*)out+row*w*4,current->r.data,current->r.length);
        row+=lines;
    }
}
EXPORT void glFinish(){if(current)current->call(Finish);}
EXPORT void glDeleteShader(u32 id){if(current)current->call(DeleteShader,id);}
EXPORT void glDeleteProgram(u32 id){if(current)current->call(DeleteProgram,id);}

// Same OHOS window lifetime and acquire-fence contract as Vulkan WSI.
// Copy only the visible pixels. The padded rows and gralloc metadata are
// owned by the compositor. GLES and native windows have opposite Y origins.
EXPORT int maleglesOpenWindow(void* window,u32 w,u32 h){
    if(!window||!maleglesOpen(w,h))return 0;
    auto s=current->surface=new wsi::Surface{};
    if(!s||!s->open(window)||s->option(window,0,int(w),int(h))||
       s->option(window,3,12)||s->option(window,5,u64(0x502))){
        maleglesClose();return 0;
    }
    return 1;
}
static bool copyFrame(Client& c,BufferHandle* h){
    if(!h||h->fd<0||h->format!=12||h->width!=int(c.width)||h->height!=int(c.height)||
       h->stride<int(4*c.width)||h->size<=0||u64(h->stride)*c.height>u64(h->size))return false;
    auto bytes=size_t(h->stride)*c.height;
    struct stat st;
    if(fstat(h->fd,&st)||st.st_size<0||u64(st.st_size)<bytes)return false;
    auto dst=(u8*)mmap(nullptr,bytes,PROT_WRITE,MAP_SHARED,h->fd,0);
    if(dst==MAP_FAILED)return false;
    cpu_sync(h->fd,false);
    bool ok=true;
    u32 row=4*c.width;
    for(u32 y=0;y<c.height;){
        u32 rows=MaxPayload/row;
        if(rows>c.height-y)rows=c.height-y;
        c.call(Read,0,y,c.width,rows);
        if(c.r.error||c.r.length!=row*rows){ok=false;break;}
        for(u32 i=0;i<rows;i++)
            memcpy(dst+size_t(c.height-1-y-i)*h->stride,c.r.data+i*row,row);
        y+=rows;
    }
    cpu_sync(h->fd,true);
    munmap(dst,bytes);
    return ok;
}
EXPORT int maleglesSwapBuffers(){
    if(!current||!current->surface)return 0;
    auto s=current->surface;
    void* buffer=nullptr;int fence=-1;
    if(s->request(s->window,&buffer,&fence))return 0;
    if(wsi::ready(fence)&&copyFrame(*current,s->handle(buffer))&&
       !s->flush(s->window,buffer,-1,{}))return 1;
    s->abortBuffer(s->window,buffer);
    return 0;
}
