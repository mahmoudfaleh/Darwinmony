#include <android/hardware_buffer.h>
#include <EGL/eglext.h>
#include <GLES2/gl2ext.h>
#include <unistd.h>
#include <poll.h>

// Render through an EGL image, wait on the exported native fence,
// and verify an odd-width allocation using the allocator's stride in pixels.
static string bufferTest(EGLDisplay display) {
    auto getBuffer=(PFNEGLGETNATIVECLIENTBUFFERANDROIDPROC)eglGetProcAddress("eglGetNativeClientBufferANDROID");
    auto create=(PFNEGLCREATEIMAGEKHRPROC)eglGetProcAddress("eglCreateImageKHR");
    auto destroy=(PFNEGLDESTROYIMAGEKHRPROC)eglGetProcAddress("eglDestroyImageKHR");
    auto bind=(PFNGLEGLIMAGETARGETRENDERBUFFERSTORAGEOESPROC)eglGetProcAddress("glEGLImageTargetRenderbufferStorageOES");
    auto sync=(PFNEGLCREATESYNCKHRPROC)eglGetProcAddress("eglCreateSyncKHR");
    auto release=(PFNEGLDESTROYSYNCKHRPROC)eglGetProcAddress("eglDestroySyncKHR");
    auto dupFence=(PFNEGLDUPNATIVEFENCEFDANDROIDPROC)eglGetProcAddress("eglDupNativeFenceFDANDROID");
    const char *ext=eglQueryString(display,EGL_EXTENSIONS);
    if(!ext || !strstr(ext,"EGL_ANDROID_native_fence_sync") || !getBuffer || !create ||
       !destroy || !bind || !sync || !release || !dupFence) return "Buffer/fence API unavailable";

    AHardwareBuffer_Desc desc{};
    desc.width=257; desc.height=129; desc.layers=1;
    desc.format=AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM;
    desc.usage=AHARDWAREBUFFER_USAGE_GPU_COLOR_OUTPUT|AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN;
    AHardwareBuffer *buffer=nullptr;
    if(AHardwareBuffer_allocate(&desc,&buffer)) return "AHB allocation failed";
    AHardwareBuffer_describe(buffer,&desc);
    auto image=create(display,EGL_NO_CONTEXT,EGL_NATIVE_BUFFER_ANDROID,getBuffer(buffer),nullptr);
    string result="EGL buffer import failed";
    if(image) {
        GLuint rb=0,fb=0;
        glGenRenderbuffers(1,&rb);
        glBindRenderbuffer(GL_RENDERBUFFER,rb);
        bind(GL_RENDERBUFFER,image);
        glGenFramebuffers(1,&fb);
        glBindFramebuffer(GL_FRAMEBUFFER,fb);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_RENDERBUFFER,rb);
        if(glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE) {
            glClearColor(0,1,0,1);
            glClear(GL_COLOR_BUFFER_BIT);
            auto fence=sync(display,EGL_SYNC_NATIVE_FENCE_ANDROID,nullptr);
            glFlush();
            result="Native fence export failed";
            if(fence) {
                int fd=dupFence(display,fence);
                release(display,fence);
                if(fd>=0) {
                    void *ptr=nullptr;
                    pollfd wait{fd,POLLIN,0};
                    bool signaled=poll(&wait,1,5000)>0 && wait.revents==POLLIN;
                    close(fd);
                    int status=signaled ? AHardwareBuffer_lock(buffer,AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN,-1,nullptr,&ptr) : -1;
                    result=signaled?"AHB lock failed":"Native fence wait failed";
                    if(!status) {
                        bool good=true;
                        for(unsigned y=0;y<desc.height;y++)
                            for(unsigned x=0;x<desc.width;x++)
                                if(memcmp((char*)ptr+4*(y*desc.stride+x),"\0\xff\0\xff",4)) good=false;
                        if(AHardwareBuffer_unlock(buffer,nullptr)) good=false;
                        result=good?"PASS · EGL buffer + native fence":"FAIL · AHB readback";
                    }
                }
            }
        }
        glDeleteFramebuffers(1,&fb);
        glDeleteRenderbuffers(1,&rb);
        destroy(display,image);
    }
    AHardwareBuffer_release(buffer);
    return result+" · RGBA8 stride "+to_string(desc.stride)+" px";
}
