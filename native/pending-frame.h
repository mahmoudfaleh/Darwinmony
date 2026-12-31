#pragma once
#include "disp.h"

// Surface callbacks and the display socket serialize access under the screen lock.
// Keep only the newest complete layer list while Android has no surface.
struct PendingFrame {
    DLayer layers[D_MAXL]{};
    u32 count=0;
    template<class Drop> void clear(Drop drop){
        for(u32 i=0;i<count;i++)if(!(layers[i].flags&1))drop(layers[i].ino);
        count=0;
    }
    template<class Pin,class Drop> bool save(const DLayer* src,u32 n,Pin pin,Drop drop){
        if(n>D_MAXL)return false;
        // Pin before dropping the old list. The same buffer can appear in both.
        for(u32 i=0;i<n;i++)if(!(src[i].flags&1)&&!pin(src[i].ino)){
            for(u32 j=0;j<i;j++)if(!(src[j].flags&1))drop(src[j].ino);
            return false;
        }
        clear(drop);
        for(u32 i=0;i<n;i++){layers[i]=src[i];layers[i].fence=-1;}
        count=n;return true;
    }
};
