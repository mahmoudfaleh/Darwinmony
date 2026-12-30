// libteec.so: the door to the security chip's programs. There is no such chip here, so every program gets the answer it got before ("nobody there"), except two:
// User authentication (useriam, from HarmonyOS 7.0.0.130 on) finds its program in libuser_auth_tee.z.so (chip/user_auth_tee.cpp), and
// HarmonyOS' developer mode (dsmm_service, Settings > Developer options). It asks the chip to remember the switch; the machine's own store does it (phone: the file the system reads at its start, Mac: the terminal msh.clock).
#include <dlfcn.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <termios.h>
#include <unistd.h>
#define OUT __attribute__((visibility("default")))
typedef union { struct { unsigned a,b; } v; struct { void*p; unsigned n; } m; } Param;
typedef struct { unsigned started,types; Param p[4]; void*session; int cancel; } Op;
enum { NOBODY=0xffff5002u, MEMORY=0xffff000cu, UNSUPPORTED=0xffff000au };
static int runs(const char*n){ char b[2048]; int f=open("/proc/self/cmdline",O_RDONLY|O_CLOEXEC); ssize_t k=f<0?0:read(f,b,2047),l=strlen(n); if(f>=0)close(f); for(ssize_t i=0;i+l<k;i++)if(!memcmp(b+i,n,l))return 1; return 0; }
static int dsmm(void){ static int is=-1; if(is<0)is=runs("dsmm"); return is; }
static int useriam(void){ static int is=-1; if(is<0)is=runs("useriam"); return is; }
// useriam also asks for programs that are not here, so its session is known by the program's number
static const unsigned char AUTH[16]={0x6f,0x79,0xa7,0xa3,0x71,0xd0,0x5b,0x47,0x91,0x8b,0x6e,0x0c,0x71,0x31,0x60,0x69}; enum { AUTH_SESSION=0x55494153 };
typedef int Auth(unsigned,const void*,unsigned,void*,unsigned,void*,unsigned);
static Auth*auth(void){ static Auth*f; if(!f){ void*h=dlopen("libuser_auth_tee.z.so",RTLD_NOW|RTLD_LOCAL); if(h)f=(Auth*)dlsym(h,"user_auth_tee"); } return f; }
static int file(int on){ mkdir("/proc/dsmm",0777); int f=open("/proc/dsmm/developer",O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC,0666); if(f<0)return -1; char s[64]; int n=snprintf(s,64,"const.security.developermode.state=%s\n",on?"true":"false"); n=write(f,s,n)==n?0:-1; fsync(f); close(f); return n; }
static int machine(int on){ char b[8192]; int f=open("/proc/cmdline",O_RDONLY|O_CLOEXEC); ssize_t k=f<0?0:read(f,b,8191); if(f>=0)close(f); b[k>0?k:0]=0; char*d=strstr(b,"msh.clock="); if(!d)return -1; d+=10; d[strcspn(d," \n")]=0; f=open(d,O_WRONLY|O_NOCTTY|O_CLOEXEC); if(f<0)return -1; const char*s=on?"\nDEVELOPER 1\n":"\nDEVELOPER 0\n"; int e=write(f,s,strlen(s))<0?-1:0; tcdrain(f); close(f); return e; }
OUT unsigned TEEC_InitializeContext(const char*n,void*c){ (void)n; (void)c; return dsmm()||useriam()?0:NOBODY; }
OUT void TEEC_FinalizeContext(void*c){ (void)c; }
OUT unsigned TEEC_OpenSession(void*c,void*s,const void*u,unsigned m,const void*d,Op*o,unsigned*r){ (void)c;(void)m;(void)d;(void)o; if(r)*r=0; if(useriam()&&s&&u&&!memcmp(u,AUTH,16)&&auth()){ *(unsigned*)s=AUTH_SESSION; return 0; } return dsmm()?0:NOBODY; }
OUT void TEEC_CloseSession(void*s){ (void)s; }
// developer mode, command 0: the switch, its new state as the first value
OUT unsigned TEEC_InvokeCommand(void*s,unsigned cmd,Op*o,unsigned*r){ if(r)*r=0; if(!o)return NOBODY; if(useriam())return s&&*(unsigned*)s==AUTH_SESSION&&!auth()(cmd,o->p[0].m.p,o->p[0].m.n,o->p[1].m.p,o->p[1].m.n,o->p[2].m.p,o->p[2].m.n)?0:NOBODY; if(!dsmm())return NOBODY; if(cmd||(o->types&15)!=1)return UNSUPPORTED; int on=o->p[0].v.a!=0; return machine(on)&&file(on)?0xffff0000u:0; }
OUT unsigned TEEC_RegisterSharedMemory(void*c,void*m){ (void)c;(void)m; return NOBODY; }
OUT unsigned TEEC_AllocateSharedMemory(void*c,void*m){ (void)c;(void)m; return MEMORY; }
OUT void TEEC_ReleaseSharedMemory(void*m){ (void)m; }
OUT void TEEC_RequestCancellation(void*o){ (void)o; }
OUT unsigned TEEC_SendSecfile(const char*p,void*s){ (void)p;(void)s; return NOBODY; }
OUT unsigned TEEC_GetTEEVersion(void){ return 0; }
OUT int tee_open(const char*n,int f,int m){ (void)n;(void)f;(void)m; return -1; }
OUT void tee_close(int*f){ (void)f; }
OUT int TeeSocket;
