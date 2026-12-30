#pragma once
#include "../../protocol/disp.h"
#include <sys/socket.h>
#include <android/hardware_buffer.h>
#include <poll.h>
#include <unistd.h>

// The producer owns the original allocation. Vulkan receives the complete
// native handle, never an assumed single dma-buf or a linear row layout.
struct Bridge {
    AHardwareBuffer *original{}, *received{};
    AHardwareBuffer_Desc desc{};
    static constexpr unsigned width=257, height=129;
    ~Bridge() {
        if(received) AHardwareBuffer_release(received);
        if(original) AHardwareBuffer_release(original);
    }

    bool allocate(string& out) {
        uint32_t bytes=d_row(width*4,4);
        desc.width=bytes/4;
        desc.height=(((bytes*height+4095)&~4095u)+D_META+bytes-1)/bytes;
        desc.layers=1;
        desc.format=AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM;
        desc.usage=0x22|0x100|0x200|0x800; // native/screen.cc, uncached
        int err=AHardwareBuffer_allocate(&desc,&original);
        if(err) { out+="Display allocation "+to_string(err)+"\n"; return false; }
        AHardwareBuffer_describe(original,&desc);
        out+="Display stride "+to_string(desc.stride*4)+" / expected "+to_string(bytes)+" bytes\n";
        if(desc.stride*4!=bytes) out+="Guest stride mismatch\n";
        int pair[2];
        if(socketpair(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0,pair)) return false;
        err=AHardwareBuffer_sendHandleToUnixSocket(original,pair[0]);
        if(!err) err=AHardwareBuffer_recvHandleFromUnixSocket(pair[1],&received);
        close(pair[0]); close(pair[1]);
        if(err) { out+="Socket transfer "+to_string(err)+"\n"; return false; }
        out+="PASS · AHB socket transfer\n";
        return true;
    }

    bool verify(int fd,string& out) {
        if(fd>=0) {
            pollfd p{fd,POLLIN,0};
            bool ready=poll(&p,1,5000)>0 && p.revents==POLLIN;
            close(fd);
            if(!ready) { out+="Sync file wait failed\n"; return false; }
            out+="PASS · Vulkan sync file\n";
        } else out+="Fence already signaled (-1)\n";
        void* ptr=nullptr;
        if(AHardwareBuffer_lock(original,AHARDWAREBUFFER_USAGE_CPU_READ_RARELY,-1,nullptr,&ptr)) {
            out+="CPU lock failed\n"; return false;
        }
        bool ok=true;
        for(unsigned y=0;y<height && ok;y++)
            for(unsigned x=0;x<width;x++)
                if(memcmp((char*)ptr+4*(desc.stride*y+x),"\xff\0\xff\xff",4)) { ok=false; break; }
        if(AHardwareBuffer_unlock(original,nullptr)) ok=false;
        out+=ok?"PASS · Vulkan → shared RGBA8 readback\n":"FAIL · shared pixels\n";
        return ok && desc.stride*4==d_row(width*4,4);
    }
};
