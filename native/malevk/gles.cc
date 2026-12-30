#include "malegles.h"
#include <EGL/egl.h>
#include <GLES2/gl2.h>
#include <sys/socket.h>
#include <errno.h>
#include <string.h>
namespace malegles {
struct Offscreen {
    EGLDisplay d=EGL_NO_DISPLAY;
    EGLContext context=EGL_NO_CONTEXT;
    EGLSurface surface=EGL_NO_SURFACE;
    ~Offscreen(){
        if(d==EGL_NO_DISPLAY)return;
        eglMakeCurrent(d,EGL_NO_SURFACE,EGL_NO_SURFACE,EGL_NO_CONTEXT);
        if(surface)eglDestroySurface(d,surface);
        if(context)eglDestroyContext(d,context);
        // The Android app shares its display with other renderers.
        eglReleaseThread();
    }
    bool init(u32 w,u32 h){
        if(!w||!h||w>4096||h>4096)return false;
        d=eglGetDisplay(EGL_DEFAULT_DISPLAY);
        if(!d||!eglInitialize(d,nullptr,nullptr))return false;
        EGLint config[]={EGL_SURFACE_TYPE,EGL_PBUFFER_BIT,EGL_RENDERABLE_TYPE,EGL_OPENGL_ES2_BIT,
            EGL_RED_SIZE,8,EGL_GREEN_SIZE,8,EGL_BLUE_SIZE,8,EGL_ALPHA_SIZE,8,EGL_NONE};
        EGLConfig c;EGLint count=0;
        if(!eglChooseConfig(d,config,&c,1,&count)||!count)return false;
        EGLint ca[]={EGL_CONTEXT_CLIENT_VERSION,2,EGL_NONE};
        EGLint sa[]={EGL_WIDTH,int(w),EGL_HEIGHT,int(h),EGL_NONE};
        context=eglCreateContext(d,c,EGL_NO_CONTEXT,ca);
        surface=eglCreatePbufferSurface(d,c,sa);
        return context&&surface&&eglMakeCurrent(d,surface,surface,context);
    }
};
static bool execute(const Packet& p,Reply& r,u32 width,u32 height){
    auto a=p.args;
    if(p.length&&p.op!=Source&&p.op!=BindAttribute&&p.op!=Draw)return false;
    GLint value=0;
    switch(p.op){
    case ClearColor:{
        GLfloat color[4];memcpy(color,a,16);
        glClearColor(color[0],color[1],color[2],color[3]);break;
    }
    case Clear:glClear(a[0]);break;
    case Viewport:glViewport(a[0],a[1],a[2],a[3]);break;
    case NewShader:r.result=glCreateShader(a[0]);break;
    case Source:{
        auto text=(const GLchar*)p.data;GLint len=p.length;
        glShaderSource(a[0],1,&text,&len);break;
    }
    case Compile:glCompileShader(a[0]);break;
    case ShaderStatus:glGetShaderiv(a[0],GL_COMPILE_STATUS,&value);r.result=value;break;
    case NewProgram:r.result=glCreateProgram();break;
    case Attach:glAttachShader(a[0],a[1]);break;
    case BindAttribute:
        if(!p.length||p.length>256||p.data[p.length-1])return false;
        glBindAttribLocation(a[0],a[1],(const GLchar*)p.data);break;
    case Link:glLinkProgram(a[0]);break;
    case ProgramStatus:glGetProgramiv(a[0],GL_LINK_STATUS,&value);r.result=value;break;
    case Use:glUseProgram(a[0]);break;
    case Draw:
        if(a[0]>GL_TRIANGLE_FAN||a[1]<2||a[1]>4||!a[2]||a[2]>8192||
           p.length!=a[1]*a[2]*4)return false;
        glVertexAttribPointer(0,a[1],GL_FLOAT,GL_FALSE,0,p.data);
        glEnableVertexAttribArray(0);
        glDrawArrays(a[0],0,a[2]);
        glDisableVertexAttribArray(0);
        break;
    case Read:
        if(a[0]>=width||a[1]>=height||a[2]>width-a[0]||a[3]>height-a[1]||
           a[2]*a[3]>MaxPayload/4)return false;
        r.length=4*a[2]*a[3];
        memset(r.data,0,r.length);
        glReadPixels(a[0],a[1],a[2],a[3],GL_RGBA,GL_UNSIGNED_BYTE,r.data);
        break;
    case DeleteShader:glDeleteShader(a[0]);break;
    case DeleteProgram:glDeleteProgram(a[0]);break;
    case Finish:glFinish();break;
    case Error:r.result=glGetError();break;
    default:return false;
    }
    r.error=glGetError();
    return true;
}
}
extern "C" __attribute__((visibility("default"))) void malemony_gles(int socket,u32 w,u32 h){
    using namespace malegles;
    Offscreen ctx;
    u32 ready=ctx.init(w,h);
    if(send(socket,&ready,4,MSG_NOSIGNAL)!=4||!ready)return;
    Packet p;
    Reply r;
    for(;;){
        ssize_t n=recv(socket,&p,sizeof p,MSG_TRUNC);
        if(n<0&&errno==EINTR)continue;
        if(n<24||n>ssize_t(sizeof p)||p.length>MaxPayload||n!=p.bytes())return;
        r.result=r.error=r.length=0;
        if(!execute(p,r,w,h))return;
        if(send(socket,&r,12+r.length,MSG_NOSIGNAL)!=12+r.length)return;
    }
}
