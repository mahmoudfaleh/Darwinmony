#include "malemony-window.h"
// OHOS native_window ABI (interface_sdk_c/graphic/graphic_2d/native_window/external_window.h).
// Resolve it only when creating a real surface. Discovery also works in early boot.
namespace wsi {
// The launcher reads this same log for render_service startup failures.
// No handles, application data, or shader contents are recorded.
static void trace(const char* event,const char* detail=""){
#ifdef MALEVK_GUEST_LOG
    static u32 lines;
    if(__atomic_fetch_add(&lines,1,__ATOMIC_RELAXED)>=192)return;
    int fd=open("/dev/msh/malemony.log",O_WRONLY|O_APPEND|O_CREAT|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK,0600);
    if(fd<0)return;
    struct stat st;
    if(!fstat(fd,&st)&&S_ISREG(st.st_mode)&&st.st_size<262144){
        char safe[96]={};
        for(unsigned i=0;i<sizeof(safe)-1&&detail[i];i++){
            char c=detail[i];
            if(!((c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='_'))break;
            safe[i]=c;
        }
        dprintf(fd,"Malemony %d %s %s\n",getpid(),event,safe);
    }
    close(fd);
#endif
}
// Record one example per failed stage so a repeating error cannot crowd
// the subsequent frame and presentation events out of the launcher log.
static VkResult rejected(u32 id,const char* stage){
    static u64 seen;
    auto bit=1ull<<id;
    if(!(__atomic_fetch_or(&seen,bit,__ATOMIC_RELAXED)&bit))trace("rejected",stage);
    return VK_ERROR_FEATURE_NOT_PRESENT;
}
template<class T> VkResult list(u32* count,T* dst,const T* src,u32 size){
    if(!dst){*count=size;return VK_SUCCESS;}
    if(*count>size)*count=size;
    memcpy(dst,src,*count*sizeof(T));
    return *count<size?VK_INCOMPLETE:VK_SUCCESS;
}
static const VkExtensionProperties instanceExt[]={
    {"VK_KHR_surface",25},{"VK_OHOS_surface",1},{"VK_EXT_headless_surface",1},
    {"VK_KHR_get_physical_device_properties2",2},{"VK_KHR_external_semaphore_capabilities",1}};
static const VkExtensionProperties deviceExt[]={
    {"VK_KHR_swapchain",70},{"VK_OHOS_native_buffer",11},{"VK_OHOS_external_memory",1},
    {"VK_KHR_get_memory_requirements2",1},{"VK_KHR_bind_memory2",1},
    {"VK_KHR_dedicated_allocation",3},{"VK_KHR_external_semaphore",1},{"VK_KHR_external_semaphore_fd",1},
    {"VK_KHR_maintenance1",2},{"VK_KHR_maintenance2",1},{"VK_KHR_maintenance3",1},
    {"VK_KHR_sampler_ycbcr_conversion",14},{"VK_KHR_timeline_semaphore",2},{"VK_EXT_descriptor_indexing",2}};
template<unsigned N> bool supported(const VkExtensionProperties (&available)[N],u32 n,const char*const* names){
    for(u32 i=0;i<n;i++){
        bool found=false;
        for(auto& e:available)if(!strcmp(e.extensionName,names[i]))found=true;
        if(!found){trace("error: unsupported extension",names[i]);return false;}
    }
    return true;
}
static VkResult headless(VkInstance,const VkHeadlessSurfaceCreateInfoEXT* ci,const VkAllocationCallbacks* cb,VkSurfaceKHR* out){
    if(cb||ci->flags||ci->pNext)return VK_ERROR_FEATURE_NOT_PRESENT;
    *out=VkSurfaceKHR(new Surface{});
    return *out?VK_SUCCESS:VK_ERROR_OUT_OF_HOST_MEMORY;
}
static VkResult surface(VkInstance,const VkSurfaceCreateInfoOHOS* ci,const VkAllocationCallbacks* cb,VkSurfaceKHR* out){
    if(cb||ci->flags||ci->pNext||!ci->window)return VK_ERROR_FEATURE_NOT_PRESENT;
    auto s=new Surface{};
    if(!s)return VK_ERROR_OUT_OF_HOST_MEMORY;
    if(!s->open(ci->window)){trace("error: native window unavailable");delete s;return VK_ERROR_SURFACE_LOST_KHR;}
    *out=VkSurfaceKHR(s);
    return VK_SUCCESS;
}
static void destroySurface(VkInstance,VkSurfaceKHR s,const VkAllocationCallbacks*){delete (Surface*)s;}
static VkResult support(VkPhysicalDevice,u32 family,VkSurfaceKHR s,VkBool32* out){
    *out=s&&!family;return VK_SUCCESS;
}
static VkResult caps(VkPhysicalDevice,VkSurfaceKHR,VkSurfaceCapabilitiesKHR* out){
    *out={2,4,{~0u,~0u},{1,1},{16384,16384},1,VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR,
        VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR,VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT};
    return VK_SUCCESS;
}
static VkResult formats(VkPhysicalDevice,VkSurfaceKHR,u32* n,VkSurfaceFormatKHR* out){
    const VkSurfaceFormatKHR x={VK_FORMAT_R8G8B8A8_UNORM,VK_COLOR_SPACE_SRGB_NONLINEAR_KHR};
    return list(n,out,&x,1);
}
static VkResult modes(VkPhysicalDevice,VkSurfaceKHR,u32* n,VkPresentModeKHR* out){
    const VkPresentModeKHR x=VK_PRESENT_MODE_FIFO_KHR;
    return list(n,out,&x,1);
}
struct Sync {
    bool ready=false;
    void set(bool v){__atomic_store_n(&ready,v,__ATOMIC_RELEASE);}
    bool get(){return __atomic_load_n(&ready,__ATOMIC_ACQUIRE);}
};
static VkResult fence(VkDevice,const VkFenceCreateInfo* ci,const VkAllocationCallbacks* cb,VkFence* out){
    if(cb||ci->pNext||ci->flags&~VK_FENCE_CREATE_SIGNALED_BIT)return VK_ERROR_FEATURE_NOT_PRESENT;
    *out=VkFence(new Sync{bool(ci->flags)});
    return *out?VK_SUCCESS:VK_ERROR_OUT_OF_HOST_MEMORY;
}
static void destroyFence(VkDevice,VkFence f,const VkAllocationCallbacks*){delete (Sync*)f;}
static VkResult status(VkDevice,VkFence f){return ((Sync*)f)->get()?VK_SUCCESS:VK_NOT_READY;}
static VkResult reset(VkDevice,u32 n,const VkFence* f){
    for(u32 i=0;i<n;i++)((Sync*)f[i])->set(false);
    return VK_SUCCESS;
}
static VkResult wait(VkDevice,u32 n,const VkFence* f,VkBool32 all,u64 timeout){
    auto start=now();
    for(;;){
        u32 count=0;
        for(u32 i=0;i<n;i++)count+=((Sync*)f[i])->get();
        if(count==n||(count&&!all))return VK_SUCCESS;
        if(now()-start>=timeout)return VK_TIMEOUT;
        usleep(100);
    }
}
#include "malevk-semaphore.h"
static VkResult waitFd(int fd){return ready(fd)?VK_SUCCESS:VK_ERROR_DEVICE_LOST;}
using namespace malevk;
struct Program {
    VkDevice device;
    Layout layout;
    Geometry geo;
    u32 vs,fs;
    u64 used[4]{};
    // Direct SPIR-V decorations precede global variables. The host still validates
    // both complete modules and checks the types of every transmitted resource.
    bool descriptors(const Slot& module,u32 stage){
        static_assert(MaxBindings<=64);
        auto words=module.size/4;
        auto spv=(const u32*)module.data;
        if(!spv||module.size%4||words<5||words>MaxShaderWords||spv[0]!=0x07230203||
           !spv[3]||spv[3]>4096)return false;
        struct Decoration {unsigned short set,binding;};
        Decoration ids[4096]{};
        for(u32 i=5;i<words;){
            auto op=spv+i;
            u32 n=op[0]>>16,kind=op[0]&65535;
            if(!n||n>words-i)return false;
            if(kind==71){ // OpDecorate
                if(n<3||op[1]>=spv[3])return false;
                auto& id=ids[op[1]];
                if(op[2]==34){
                    if(n!=4||op[3]>=4)return false;
                    id.set=op[3]+1;
                }else if(op[2]==33){
                    if(n!=4||op[3]>=1024)return false;
                    id.binding=op[3]+1;
                }
            }else if(kind==59){ // OpVariable
                if(n<4||op[2]>=spv[3])return false;
                if(op[3]==0||op[3]==2||op[3]==12){
                    auto id=ids[op[2]];
                    if(!id.set||id.set>layout.count||!id.binding)return false;
                    auto& set=layout.sets[id.set-1];
                    int j=set.find(id.binding-1);
                    if(j<0||!(set.stages[j]&stage))return false;
                    used[id.set-1]|=1ull<<j;
                }
            }
            i+=n;
        }
        return true;
    }
    alignas(4) u8 code[8*MaxShaderWords];
    VkViewport view;
    VkRect2D clip;
    bool dynamicView,dynamicClip;
};
struct Buffer {u32 size,usage;u8* data;};
// Pack row-padded OHOS sources into the fixed-size RGBA sampler payload.
// Oversize sources use nearest-neighbour reduction for this inline transport.
namespace {
struct TextureSource {
    const u8* base{};
    u32 pitch{};
    Guest::Image* image{};
    int dma=-1;
    bool bind(Guest* g,Guest::Image* im){
        image=im;base=g->pixels(im,pitch);
        if(im->imported)for(auto& m:g->imports)if(m.token==im->memory)dma=m.fd;
        return base!=nullptr;
    }
    // Limited-range BT.601 for OHOS NV12 buffers without color metadata.
    static u8 channel(int v){return v<0?0:v>65280?255:u8((v+128)>>8);}
    void pack(u8* dst,u32 w,u32 h)const{
        if(dma>=0)cpu_sync(dma,false);
        for(u32 y=0;y<h;y++){
            auto row=base+(y*image->h/h)*pitch;
            for(u32 x=0;x<w;x++,dst+=4){
                u32 sx=x*image->w/w;
                if(image->nv12){
                    auto uv=base+(((image->h+1)&~1u)+(y*image->h/h)/2)*pitch+(sx&~1u);
                    int l=298*(int(row[sx])-16),u=int(uv[0])-128,v=int(uv[1])-128;
                    dst[0]=channel(l+409*v);dst[1]=channel(l-100*u-208*v);
                    dst[2]=channel(l+516*u);dst[3]=255;
                    continue;
                }
                auto p=row+sx*image->bpp();
                if(image->format==VK_FORMAT_R8_UNORM){
                    dst[0]=p[0];dst[1]=dst[2]=0;dst[3]=255;
                }else if(image->format==VK_FORMAT_B8G8R8A8_UNORM){
                    dst[0]=p[2];dst[1]=p[1];dst[2]=p[0];dst[3]=p[3];
                }else memcpy(dst,p,4);
            }
        }
        if(dma>=0)cpu_sync(dma,true);
    }
};
}
struct DrawState {
    Program* program;
    Set* sets[4];
    bool indexed,hasView,hasClip;
    VkViewport view;
    VkRect2D clip;
    u8 *vertex[MaxStreams],*indices;
    u32 vertexBytes[MaxStreams],indexSize,count;
    // Use the recorded draw ranges, not the capacity of an entire upload
    // arena. Indices are read at submission after any queued copies.
    bool ranges(const Batch& batch,u32 slot,Geometry& geo)const{
        u32 active=0,vertices=0,indicesUsed=0,instances=0;
        if(batch.count>MaxOps)return false;
        for(u32 i=0;i<batch.count;i++){
            auto& op=batch.ops[i];auto d=op.data;
            if(op.code==Bind)active=d[0];
            if(active!=slot+1)continue;
            if(op.code==DrawArrays||op.code==DrawIndexed){
                if(d[3]>~0u-d[1])return false;
                if(instances<d[3]+d[1])instances=d[3]+d[1];
            }
            if(op.code==DrawArrays){
                if(d[2]>0x7fffffffu||d[0]>0x7fffffffu-d[2])return false;
                if(vertices<d[2]+d[0])vertices=d[2]+d[0];
            }else if(op.code==DrawIndexed){
                if(!indices||!indexSize||d[2]>count||d[0]>count-d[2]||d[2]+d[0]>StreamBytes/4)return false;
                if(indicesUsed<d[2]+d[0])indicesUsed=d[2]+d[0];
                for(u32 j=0;j<d[0];j++){
                    u32 raw=0;memcpy(&raw,indices+(d[2]+j)*indexSize,indexSize);
                    long long at=(long long)raw+int32_t(d[4]);
                    if(at<0||at>=0x7fffffff)return false;
                    if(vertices<=at)vertices=u32(at)+1;
                }
            }
        }
        for(u32 b=0;b<MaxStreams;b++)if(auto end=geo.footprint(b)){
            auto& stream=geo.streams[b];
            stream.count=stream.rate?instances:vertices;
            if(!stream.count||!vertex[b])return false;
            u64 size=u64(stream.count-1)*stream.stride+end;
            if(size>vertexBytes[b]||size>StreamBytes-geo.vertices)return false;
            stream.base=geo.vertices;
            geo.vertices+=(u32(size)+3)&~3u;
        }
        geo.indices=indicesUsed*4;
        return true;
    }
    VkResult sendProgram(int socket,u32 slot,VkImage target,const Batch& batch)const{
        auto p=program;
        auto geo=p->geo;
        if(!ranges(batch,slot,geo)){
            trace("error: unsupported draw range");
            return rejected(0,"draw_range");
        }
        TextureSource sources[MaxSamples]{},entries[MaxTable]{};
        const u8* blocks[MaxBlocks]{};
        for(u32 i=0;i<p->layout.count;i++){
            auto& layout=p->layout.sets[i];
            if(!p->used[i])continue;
            auto set=sets[i];
            if(!set||!set->allocated||!layout.matches(set->layout))return rejected(1,"set_layout");
            for(u32 j=0;j<layout.count;j++){
                if(!(p->used[i]&(1ull<<j)))continue;
                if(layout.tableSize&&layout.bindings[j]==layout.tableBinding){
                    if(geo.tableCount||set->length>layout.tableSize)return rejected(2,"table_length");
                    geo.tableSet=i;geo.tableBinding=layout.tableBinding;geo.tableCount=layout.tableSize;
                    for(u32 k=0;k<set->length;k++){
                        if(!set->table[k])continue;
                        auto& src=entries[k];
                        auto image=guest(p->device)->resource(set->table[k]);
                        if(!image)continue; // Partially bound sets may retain unused, expired views.
                        if(!src.bind(guest(p->device),image)||set->tableSamplers[k]>=384)return rejected(3,"table_mapping");
                        auto& entry=geo.table[k];
                        entry.w=image->w>MaxEdge?MaxEdge:image->w;
                        entry.h=image->h>MaxEdge?MaxEdge:image->h;
                        entry.sampler=set->tableSamplers[k];
                    }
                    if(!geo.tableBytes()){trace("error: no resident textures in sampler array");return rejected(4,"empty_table");}
                    continue;
                }
                if(blockType(layout.types[j])){
                    auto& info=set->buffers[j];
                    auto b=(Buffer*)info.buffer;
                    if(!b)return rejected(5,"buffer_missing");
                    bool storage=layout.types[j]==VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
                    if(!b->data||!(b->usage&(storage?VK_BUFFER_USAGE_STORAGE_BUFFER_BIT:VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT))||
                       info.offset>=b->size||info.offset%16||geo.blocks>=MaxBlocks)return rejected(6,"buffer_binding");
                    auto remaining=b->size-info.offset;
                    auto size=info.range==VK_WHOLE_SIZE?remaining:info.range;
                    if(!size||size>remaining||size>(storage?StorageBytes:UniformBytes))return rejected(7,"buffer_range");
                    blocks[geo.blocks]=b->data+info.offset;
                    geo.buffers[geo.blocks++]={i,layout.bindings[j],layout.types[j],u32(size)};
                    continue;
                }
                if(layout.types[j]==VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT){
                    if(!target||geo.samples>=MaxSamples||set->images[j]!=target)return rejected(8,"input_view");
                    geo.images[geo.samples++]={i,layout.bindings[j],0,0};
                    continue;
                }
                auto image=guest(p->device)->resource(set->images[j]);
                if(!image||geo.samples>=MaxSamples)return rejected(9,"sample_view");
                auto& src=sources[geo.samples];
                if(!src.bind(guest(p->device),image))return rejected(10,"sample_mapping");
                geo.images[geo.samples++]={i,layout.bindings[j],
                    image->w>MaxEdge?MaxEdge:image->w,image->h>MaxEdge?MaxEdge:image->h,set->samplers[j]};
            }
        }
        if(!geo.valid())return rejected(11,"geometry");
        auto fixed=sizeof(geo)+geo.vertices+geo.indices+geo.blockBytes();
        // Leave room for metadata when both sampled images reach the edge limit.
        while(fixed+geo.imageBytes()>ProgramBytes){
            bool reduced=false;
            for(u32 i=0;i<geo.samples;i++){
                auto& im=geo.images[i];
                if(im.w>1){im.w=(im.w+1)/2;reduced=true;}
                if(im.h>1){im.h=(im.h+1)/2;reduced=true;}
            }
            for(u32 i=0;i<geo.tableCount;i++){
                auto& im=geo.table[i];
                if(im.w>1){im.w=(im.w+1)/2;reduced=true;}
                if(im.h>1){im.h=(im.h+1)/2;reduced=true;}
            }
            if(!reduced){trace("error: program packet too large");return rejected(12,"packet_capacity");}
        }
        auto packet=(Upload*)malloc(sizeof(Upload));
        if(!packet)return VK_ERROR_OUT_OF_HOST_MEMORY;
        packet->magic=ProgramMagic;packet->width=sizeof(geo)+geo.vertices+geo.indices+geo.imageBytes()+geo.blockBytes();packet->height=slot;
        packet->vsBytes=p->vs;packet->fsBytes=p->fs;
        memcpy(packet->data,p->code,p->vs+p->fs);
        auto ptr=(u8*)packet->data+p->vs+p->fs;
        memcpy(ptr,&geo,sizeof geo);ptr+=sizeof geo;
        memset(ptr,0,geo.vertices);
        for(u32 b=0;b<MaxStreams;b++){
            auto stream=geo.streams[b];
            if(stream.count)memcpy(ptr+stream.base,vertex[b],(stream.count-1)*stream.stride+geo.footprint(b));
        }
        for(u32 i=0;i<geo.indices/4;i++){
            u32 value=0;
            memcpy(&value,indices+i*indexSize,indexSize);
            memcpy(ptr+geo.vertices+i*4,&value,4);
        }
        ptr+=geo.vertices+geo.indices;
        for(u32 i=0;i<geo.samples;i++){
            auto n=geo.images[i].w*geo.images[i].h*4;
            if(!n)continue;
            sources[i].pack(ptr,geo.images[i].w,geo.images[i].h);ptr+=n;
        }
        for(u32 i=0;i<geo.tableCount;i++){
            auto t=geo.table[i];
            if(t.w){entries[i].pack(ptr,t.w,t.h);ptr+=t.w*t.h*4;}
        }
        for(u32 i=0;i<geo.blocks;i++){
            auto n=geo.buffers[i].bytes;
            memcpy(ptr,blocks[i],n);ptr+=n;
        }
        auto bytes=packet->bytes();
        ssize_t n;
        // SOCK_SEQPACKET requires a whole record to fit in the send buffer.
        BulkHeader header{BulkMagic,bytes};
        do n=send(socket,&header,sizeof header,MSG_NOSIGNAL);while(n<0&&errno==EINTR);
        bool sent=n==sizeof header&&exchangePixels(socket,(u8*)packet,bytes,true);
        free(packet);
        if(!sent)return VK_ERROR_DEVICE_LOST;
        int32_t status;
        do n=recv(socket,&status,sizeof status,MSG_TRUNC);while(n<0&&errno==EINTR);
        if(n==sizeof status&&status)rejected(13,"host_program");
        return n==sizeof status?VkResult(status):VK_ERROR_DEVICE_LOST;
    }
};
// Local renderer packets are tightly packed. Never send row padding or
// overwrite pixels outside a framebuffer smaller than its backing image.
struct FramePlane {
    u8 *base{},*packed{};
    u32 pitch{},row{},height{};
    int dma=-1;
    ~FramePlane(){if(packed!=base)free(packed);}
    bool prepare(Guest* g,Guest::Image* im,u32 w,u32 h){
        if(!im||im->nv12||w>im->w||h>im->h||w>4096||h>4096)return false;
        base=g->pixels(im,pitch);row=w*im->bpp();height=h;
        if(!base||pitch<row)return false;
        if(im->imported)for(auto& m:g->imports)if(m.token==im->memory)dma=m.fd;
        packed=pitch==row&&dma<0?base:(u8*)malloc(row*h);
        return packed!=nullptr;
    }
    void copy(bool load){
        if(packed==base)return;
        if(dma>=0)cpu_sync(dma,false);
        for(u32 y=0;y<height;y++){
            auto p=packed+y*row,b=base+y*pitch;
            if(load)memcpy(p,b,row);else memcpy(b,p,row);
        }
        if(dma>=0)cpu_sync(dma,true);
    }
};
struct Target {
    u32 w{},h{};
    int fd=-1;
    void* buffer{};
    bool acquired=false,external=false;
    u32 usage{};
    VkDevice owner{};
    VkImage local{},second{};
    Route route{};
    VkResult render(malevk::Recorder& rec,const DrawState* draws,u32 count){
        if(external&&fd<0)return VK_ERROR_INVALID_EXTERNAL_HANDLE;
        if(!external&&!acquired)return VK_ERROR_OUT_OF_DATE_KHR;
        if(fd<0&&!local)return VK_SUCCESS; // Headless presentation discards pixels.
        DMsg msg{};
        FramePlane primary,secondary;
        u8 *pixels=nullptr,*other=nullptr;
        VkImage input=local?local:VkImage(this);
        if(local){
            auto g=guest(owner);
            auto im=g->resource(local);
            if(!primary.prepare(g,im,w,h))return VK_ERROR_MEMORY_MAP_FAILED;
            pixels=primary.packed;
            msg.type=D_MALEMONY_LOCAL;msg.w=w;msg.h=h;msg.fmt=im->format;
            msg.size=primary.row*h;
            auto begin=rec.b.ops[0].data;
            msg.n=begin[4]||begin[7]; // LOAD or partial clear needs the old image.
            if(second){
                auto aux=g->resource(second);
                if(!secondary.prepare(g,aux,w,h))return VK_ERROR_MEMORY_MAP_FAILED;
                other=secondary.packed;
                Route active{begin[9]};
                msg.usage=active.bits;msg.stride=aux->format;msg.seq=secondary.row*h;
                msg.n=active.loads()||begin[7];
                input=active.input()==2?second:active.input()==1?local:VK_NULL_HANDLE;
            }
        }
        malevk::Session session;
        auto r=session.open(fd,-1,local?&msg:nullptr);
        if(r){trace("error: renderer connection or buffer import");return r;}
        if(msg.n){primary.copy(true);secondary.copy(true);}
        if(msg.n&&!exchangePixels(session.s,pixels,msg.size,true))return VK_ERROR_DEVICE_LOST;
        if(msg.n&&other&&!exchangePixels(session.s,other,msg.seq,true))return VK_ERROR_DEVICE_LOST;
        for(u32 i=0;i<count;i++){
            r=draws[i].sendProgram(session.s,i,input,rec.b);
            if(r)return r;
        }
        r=rec.submit(session.s);
        if(!r&&local&&!exchangePixels(session.s,pixels,msg.size,false))return VK_ERROR_DEVICE_LOST;
        if(!r&&other&&!exchangePixels(session.s,other,msg.seq,false))return VK_ERROR_DEVICE_LOST;
        if(!r&&local){primary.copy(false);secondary.copy(false);}
        if(r)trace("error: queue submission");
        else {
            static bool submitted[2]{};
            if(!__atomic_exchange_n(&submitted[local?1:0],true,__ATOMIC_RELAXED))
                trace(local?"offscreen render completed":"host render completed");
        }
        return r;
    }
};
struct Chain {
    Surface* s;
    bool retired=false;
    u32 count,next=0;
    Target targets[4];
    VkImage images[4];
    void release(Target& t){
        if(t.buffer)s->abortBuffer(s->window,t.buffer);
        t.buffer=nullptr;t.fd=-1;t.acquired=false;
    }
    ~Chain(){for(auto& t:targets)release(t);}
};
static VkResult create(VkDevice,const VkSwapchainCreateInfoKHR* ci,const VkAllocationCallbacks* cb,VkSwapchainKHR* out){
    auto s=(Surface*)ci->surface;
    if(ci->oldSwapchain)((Chain*)ci->oldSwapchain)->retired=true;
    auto e=ci->imageExtent;
    if(!s||cb||ci->flags||ci->pNext||ci->minImageCount<2||ci->minImageCount>4||
       !e.width||!e.height||e.width>16384||e.height>16384||ci->imageArrayLayers!=1||
       ci->imageFormat!=VK_FORMAT_R8G8B8A8_UNORM||ci->imageColorSpace!=VK_COLOR_SPACE_SRGB_NONLINEAR_KHR||
       ci->imageUsage!=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT||ci->imageSharingMode!=VK_SHARING_MODE_EXCLUSIVE||
       ci->preTransform!=VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR||ci->compositeAlpha!=VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR||
       ci->presentMode!=VK_PRESENT_MODE_FIFO_KHR)return VK_ERROR_FEATURE_NOT_PRESENT;
    if(s->window&&(s->option(s->window,0,int(e.width),int(e.height))||
       s->option(s->window,3,12)||s->option(s->window,5,u64(0x308))))return VK_ERROR_SURFACE_LOST_KHR;
    auto c=new Chain{};
    if(!c)return VK_ERROR_OUT_OF_HOST_MEMORY;
    c->s=s;c->count=ci->minImageCount;
    for(u32 i=0;i<c->count;i++){
        c->targets[i].w=e.width;c->targets[i].h=e.height;
        c->images[i]=VkImage(&c->targets[i]);
    }
    trace("swapchain created");
    *out=VkSwapchainKHR(c);
    return VK_SUCCESS;
}
static void destroy(VkDevice,VkSwapchainKHR c,const VkAllocationCallbacks*){delete (Chain*)c;}
static VkResult images(VkDevice,VkSwapchainKHR handle,u32* n,VkImage* out){
    auto c=(Chain*)handle;
    return list(n,out,c->images,c->count);
}
static VkResult acquire(VkDevice,VkSwapchainKHR handle,u64 timeout,VkSemaphore sem,VkFence f,u32* index){
    auto c=(Chain*)handle;
    if(c->retired)return VK_ERROR_OUT_OF_DATE_KHR;
    auto s=c->s;
    for(u32 j=0;j<c->count;j++){
        u32 i=(j+c->next)%c->count;
        auto& t=c->targets[i];
        if(t.acquired)continue;
        if(s->window){
            // NativeWindow request has no per-call timeout.
            if(timeout!=UINT64_MAX)return timeout?VK_TIMEOUT:VK_NOT_READY;
            int fd=-1;
            if(s->request(s->window,&t.buffer,&fd))return VK_ERROR_SURFACE_LOST_KHR;
            auto r=waitFd(fd);
            auto h=s->handle(t.buffer);
            if(r||!h||h->fd<0||h->format!=12||u32(h->width)!=t.w||u32(h->height)!=t.h){
                c->release(t);return r?r:VK_ERROR_OUT_OF_DATE_KHR;
            }
            t.fd=h->fd;
        }
        t.acquired=true;*index=i;c->next=(i+1)%c->count;
        signal(sem,f);return VK_SUCCESS;
    }
    return timeout?VK_TIMEOUT:VK_NOT_READY;
}
static VkResult present(VkQueue,const VkPresentInfoKHR* p){
    if(p->pNext||!consume(p->waitSemaphoreCount,p->pWaitSemaphores))return VK_ERROR_FEATURE_NOT_PRESENT;
    VkResult result=VK_SUCCESS;
    for(u32 j=0;j<p->swapchainCount;j++){
        auto c=(Chain*)p->pSwapchains[j];
        u32 i=p->pImageIndices[j];
        VkResult r=VK_ERROR_OUT_OF_DATE_KHR;
        if(i<c->count&&c->targets[i].acquired){
            auto& t=c->targets[i];auto s=c->s;
            if(!t.buffer||!s->flush(s->window,t.buffer,-1,{})){
                t.buffer=nullptr;r=VK_SUCCESS;
            }else r=VK_ERROR_SURFACE_LOST_KHR;
            c->release(t);
        }
        if(p->pResults)p->pResults[j]=r;
        if(r)result=r;
    }
    return result;
}
}
