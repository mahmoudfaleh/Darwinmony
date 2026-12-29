// HarmonyOS musl does not implement pthread cancellation. Mesa only needs
// these entry points for its X11/Wayland window-system backends.
#include <errno.h>
#include <pthread.h>
int pthread_cancel(pthread_t thread){(void)thread;return ENOSYS;}
int pthread_setcanceltype(int type,int *old){(void)type;if(old)*old=PTHREAD_CANCEL_DEFERRED;return ENOSYS;}
