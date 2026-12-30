// What HarmonyOS' C library does not have and Mesa names all the same: ending a thread from outside. Only the part that drives a monitor without a compositor would do it, and that is never used here
int pthread_cancel(unsigned long t){ (void)t; return 38; } // ENOSYS
int pthread_setcanceltype(int k,int*was){ (void)k; if(was)*was=0; return 0; }

// Compiler-rt builtins that PanVK's Kirin diagnostics call but musl does not provide: 128-bit division and stack backtraces.
typedef unsigned __int128 u128;
u128 __udivti3(u128 n,u128 d){ if(!d)return 0; u128 q=0,r=0; for(int i=127;i>=0;i--){ int carry=(int)(r>>127); r=(r<<1)|((n>>i)&1); if(carry||r>=d){ r-=d; q|=((u128)1)<<i; } } return q; }
struct KbUnwindContext; int _Unwind_Backtrace(int(*fn)(void*,void*),void*arg){ (void)fn; (void)arg; return 0; } // diagnostics only: no frames
void*_Unwind_GetIP(struct KbUnwindContext*ctx){ (void)ctx; return 0; }
