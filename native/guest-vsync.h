#pragma once
// Follow the Android callback clock. Space guest pulses at the requested
// rate even when the panel frequency is not an integer multiple of it.
struct GuestVsync {
    unsigned long long last=0,callback=0;
    static int rate(int hz){return hz<=0?60:hz>120?120:hz;}
    unsigned long long pulse(unsigned long long now,unsigned hz){
        if(!now||now<=callback)return 0;
        callback=now;
        if(!hz||hz>120)hz=120;
        auto period=1000000000ull/hz;
        if(!last||now-last>=period*2)return last=now;
        if(now-last<period)return 0;
        return last+=period;
    }
};
