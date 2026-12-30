#include <jni.h>
#include <pthread.h>
#include <sys/socket.h>
#include <unistd.h>
extern "C" void* test_host(void*);
extern "C" bool test_visible();
extern "C" void Java_moe_n4tsu_ash_Main_surface(void*,void*,void*,int,int,int,int,int,int,int);
extern "C" JNIEXPORT void JNICALL Java_org_darwinmony_probe_Check_attach(JNIEnv* env,jclass,jobject surface,jint w,jint h){
    Java_moe_n4tsu_ash_Main_surface(env,nullptr,surface,w,h,60,320,257,129,0);
}
extern "C" JNIEXPORT jboolean JNICALL Java_org_darwinmony_probe_Check_visible(JNIEnv*,jclass){
    return test_visible();
}
extern "C" JNIEXPORT jint JNICALL Java_org_darwinmony_probe_Check_endpoint(JNIEnv*,jclass){
    int pair[2];
    if(socketpair(AF_UNIX,SOCK_SEQPACKET|SOCK_CLOEXEC,0,pair))return -1;
    pthread_t t;
    if(pthread_create(&t,nullptr,test_host,(void*)(long)pair[1])){
        close(pair[0]); close(pair[1]); return -1;
    }
    pthread_detach(t);
    return pair[0];
}
