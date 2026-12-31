#pragma once
#include "disp.h"
#include <sys/socket.h>
#include <errno.h>

namespace malevk {
// Local images are tightly packed. Preserve message boundaries even on short reads.
inline bool exchangePixels(int s,u8* data,u32 bytes,bool upload){
    while(bytes){
        u32 chunk=bytes>32768?32768:bytes;
        ssize_t n;
        do n=upload?send(s,data,chunk,MSG_NOSIGNAL):recv(s,data,chunk,MSG_TRUNC);
        while(n<0&&errno==EINTR);
        if(n!=ssize_t(chunk))return false;
        data+=chunk;bytes-=chunk;
    }
    return true;
}
}
