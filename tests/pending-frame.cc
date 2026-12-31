#include "../native/pending-frame.h"
#include <cassert>
int main(){
    PendingFrame frame;
    int refs[3]{};
    auto pin=[&](u64 id){if(id>=3)return false;refs[id]++;return true;};
    auto drop=[&](u64 id){assert(id<3&&refs[id]>0);refs[id]--;};
    DLayer layers[3]{};
    layers[0].ino=1;layers[1].flags=1;layers[2].ino=2;
    assert(frame.save(layers,3,pin,drop)&&refs[1]==1&&refs[2]==1);
    layers[2].ino=99;
    assert(!frame.save(layers,3,pin,drop)&&refs[1]==1&&refs[2]==1);
    assert(frame.layers[2].ino==2&&frame.layers[0].fence==-1);
    assert(frame.save(layers,2,pin,drop)&&refs[1]==1&&!refs[2]);
    assert(!frame.save(layers,D_MAXL+1,pin,drop));
    frame.clear(drop);frame.clear(drop);assert(!refs[1]&&!frame.count);
}
