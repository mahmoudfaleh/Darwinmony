#pragma once
#include "link.h"
#include "malevk.h"
#include "malevk-rows.h"

namespace malevk {
// One endpoint per allocator-backed target. Ownership of a supplied
// endpoint transfers to the session. The guest retains the target fd.
struct Session {
    int s=-1;
    Session()=default;
    Session(const Session&)=delete;
    Session& operator=(const Session&)=delete;
    ~Session(){ if(s>=0)close(s); }
    VkResult open(int target,int endpoint=-1,const DMsg* local=nullptr){
        if(s>=0)return VK_ERROR_INITIALIZATION_FAILED;
        s=endpoint>=0?endpoint:d_connect();
        if(s<0)return VK_ERROR_INITIALIZATION_FAILED;
        timeval timeout={10,0};
        setsockopt(s,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof timeout);
        setsockopt(s,SOL_SOCKET,SO_SNDTIMEO,&timeout,sizeof timeout);
        DMsg msg{};
        msg.type=D_MALEMONY_GPU;
        if(local)msg=*local;
        if(!d_send(s,msg,D_HEAD,local?nullptr:&target,local?0:1))return VK_ERROR_DEVICE_LOST;
        int32_t status;
        ssize_t n;
        do n=recv(s,&status,sizeof status,MSG_TRUNC);while(n<0&&errno==EINTR);
        return n==sizeof status?VkResult(status):VK_ERROR_DEVICE_LOST;
    }
};
}
