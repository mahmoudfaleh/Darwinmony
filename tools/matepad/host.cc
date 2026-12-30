// Only in the integration APK. Keep the screen implementation in its own TU.
#include "../../native/screen.cc"
extern "C" void* test_host(void* s){ return serve(s); }
extern "C" AHB* test_buffer(u64 ino){
    Buf* b=buf_get(ino,0);
    return b?b->b:nullptr; // client retains allocation through Commit
}
extern "C" bool test_visible(){
    sl.lock();
    bool result=visible && root && frames && onsc[0];
    sl.unlock();
    return result;
}
