// Test-only JNI entry points. The host and guest run in separate processes.
#include "../../native/screen.cc"
extern "C" void* test_host(void* s){ return serve(s); }
extern "C" bool test_visible(){
    sl.lock();
    bool result=visible && root && frames && onsc[0];
    sl.unlock();
    return result;
}
