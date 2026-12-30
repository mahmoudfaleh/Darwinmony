// Exercise the actual guest release cache and packet protocol without Vulkan.
// eventfd stands in for a sync_file only in this local transport test.
#define SYSTEM_NEW
#include "link.h"
#include <assert.h>
#include <thread>
#include <sys/eventfd.h>
using namespace malemony;
static bool signaled(int fd,int ms){
    pollfd p{fd,POLLIN,0};
    return poll(&p,1,ms)==1 && p.revents==POLLIN;
}
int main(){
    int s[2];
    assert(!socketpair(AF_UNIX,SOCK_SEQPACKET,0,s));
    X.male=s[0];
    std::thread host([&]{
        assert(sendPacket(s[1],Ready,0));
        for(unsigned i=1;i<301;i+=3){
            int f[3];
            Packet p{};
            for(int j=0;j<3;j++){
                assert(receive(s[1],p)&&p.op==Request&&p.seq==i+j);
                f[j]=eventfd(0,EFD_CLOEXEC);
                assert(f[j]>=0&&sendPacket(s[1],Exported,p.seq,f[j]));
            }
            assert(receive(s[1],p)&&p.op==Complete&&p.seq==i+1);
            for(int j=0;j<3;j++){
                if(j==2)assert(receive(s[1],p)&&p.op==Complete&&p.seq==i+2);
                assert(!eventfd_write(f[j],1));
                close(f[j]);
            }
        }
    });
    assert(ready(s[0]));
    for(unsigned i=1;i<301;i+=3){
        int a=seq_fd(i),b=seq_fd(i),c=seq_fd(i+1),d=seq_fd(i+2);
        assert(a>=0&&b>=0&&a!=b&&c>=0&&d>=0);
        assert(fcntl(a,F_GETFD)==FD_CLOEXEC);
        close(a);
        assert(!signaled(b,0)&&!signaled(c,0)&&!signaled(d,0));
        seq_done(i+1);
        assert(signaled(b,1000)&&signaled(c,1000)&&!signaled(d,0));
        seq_done(i);
        assert(seq_fd(i)<0);
        seq_done(i+2);
        assert(signaled(d,1000));
        close(b); close(c); close(d);
    }
    host.join();
    assert(X.release<0);
    assert(sendPacket(s[1],Exported,301));
    assert(request(s[0],301)<0); // missing descriptor
    assert(sendPacket(s[1],Exported,1,s[1]));
    assert(request(s[0],302)<0); // stale reply
    close(s[1]);
    assert(request(s[0],303)<0);
    close(s[0]);
}
