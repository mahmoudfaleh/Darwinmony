#include "../native/guest-vsync.h"
#include <cassert>
int main(){
    assert(GuestVsync::rate(144)==120&&GuestVsync::rate(60)==60);
    GuestVsync guest;
    unsigned long long prev=0;
    int count=0;
    for(int i=0;i<144;i++){
        auto t=1000000000ull+i*1000000000ull/144;
        auto pulse=guest.pulse(t,120);
        if(!pulse)continue;
        assert(pulse<=t&&(!prev||pulse-prev==8333333));
        prev=pulse;count++;
    }
    assert(count==120);
    assert(guest.pulse(5000000000ull,120)==5000000000ull);
    assert(!guest.pulse(5000000000ull,120)&&!guest.pulse(4999999999ull,120));
    assert(GuestVsync::rate(0)==60);
    for(int panel=60;panel<=144;panel+=6){
        GuestVsync clock;
        int emitted=0;
        for(int i=0;i<panel;i++){
            auto time=1000000000ull+i*1000000000ull/panel;
            if(clock.pulse(time,60))emitted++;
            assert(!clock.pulse(time,60));
        }
        assert(emitted==60);
    }
}
