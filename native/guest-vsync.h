#pragma once
// Android can deliver 144 Hz callbacks even when the guest runs at 120.
// Keep Android presentation on its real clock. Emit at most one guest
// pulse per callback and do not issue a burst after a pause.
struct GuestVsync {
    unsigned long long last=0;
    static int rate(int hz){return hz>120?120:hz;}
    unsigned long long pulse(unsigned long long now,unsigned hz){
        if(!hz)return now;
        auto period=1000000000ull/hz;
        if(!last||now<=last||now-last>period*2)return last=now;
        if(now-last<period)return 0;
        return last+=period;
    }
};
