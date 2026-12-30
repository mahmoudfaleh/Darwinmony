#pragma once
#include "disp.h"
#include <sys/socket.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>

// Dedicated SOCK_SEQPACKET connection after D_MALEMONY. One composer
// owns one timeline. A frame's layers all share one sync_file.
namespace malemony {
enum Op : u32 { Ready=1, Request, Complete, Exported };
struct Packet { u32 op,version; u64 seq; };
inline bool sendPacket(int socket,Op op,u64 seq,int fd=-1) {
    Packet p{op,1,seq};
    iovec io{&p,sizeof p};
    msghdr msg{};
    msg.msg_iov=&io; msg.msg_iovlen=1;
    alignas(cmsghdr) char buf[CMSG_SPACE(sizeof(int))]={};
    if(fd>=0) {
        msg.msg_control=buf; msg.msg_controllen=sizeof buf;
        auto c=CMSG_FIRSTHDR(&msg);
        c->cmsg_level=SOL_SOCKET; c->cmsg_type=SCM_RIGHTS;
        c->cmsg_len=CMSG_LEN(sizeof fd);
        memcpy(CMSG_DATA(c),&fd,sizeof fd);
    }
    ssize_t n;
    do n=sendmsg(socket,&msg,MSG_NOSIGNAL); while(n<0 && errno==EINTR);
    return n==sizeof p;
}
inline bool receive(int socket,Packet& p,int* out=nullptr) {
    iovec io{&p,sizeof p};
    msghdr msg{};
    msg.msg_iov=&io; msg.msg_iovlen=1;
    alignas(cmsghdr) char buf[CMSG_SPACE(sizeof(int))]={};
    msg.msg_control=buf; msg.msg_controllen=sizeof buf;
    ssize_t n;
    do n=recvmsg(socket,&msg,MSG_CMSG_CLOEXEC); while(n<0 && errno==EINTR);
    if(n<=0) return false;
    int fd=-1;
    bool ok=n==sizeof p && p.version==1 && !(msg.msg_flags&(MSG_TRUNC|MSG_CTRUNC));
    for(auto c=CMSG_FIRSTHDR(&msg);c;c=CMSG_NXTHDR(&msg,c)) {
        if(c->cmsg_level!=SOL_SOCKET || c->cmsg_type!=SCM_RIGHTS) continue;
        auto f=(int*)CMSG_DATA(c);
        for(unsigned i=0;i<(c->cmsg_len-CMSG_LEN(0))/sizeof(int);i++) {
            if(!out || fd>=0) { close(f[i]); ok=false; }
            else fd=f[i];
        }
    }
    if(out && fd<0) ok=false;
    if(!ok && fd>=0) close(fd);
    if(ok && out) *out=fd;
    return ok;
}
inline bool ready(int socket) {
    Packet p{};
    return receive(socket,p) && p.op==Ready && p.seq==0;
}
inline int request(int socket,u64 seq) {
    Packet p{};
    int fd=-1;
    if(!sendPacket(socket,Request,seq) || !receive(socket,p,&fd)) return -1;
    if(p.op==Exported && p.seq==seq) return fd;
    close(fd);
    return -1;
}
}
