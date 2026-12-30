// Experimental guest library. Keep out of ICD discovery until general Vulkan
// object creation and guest native-buffer extensions are supported.
#include "malevk-session.h"
#include "malevk-dispatch.h"
struct Guest {
    malevk::Session session;
    malevk::Context context;
};
EXPORT VkResult malevkOpen(int fd,u32 w,u32 h,malevk::Profile* profile){
    if(fd<0||!profile||!w||!h)return VK_ERROR_INITIALIZATION_FAILED;
    Guest* guest=new Guest;
    if(!guest)return VK_ERROR_OUT_OF_HOST_MEMORY;
    VkResult r=guest->session.open(fd);
    if(r){delete guest;return r;}
    guest->context.socket=guest->session.s;
    guest->context.w=w;guest->context.h=h;
    *profile=guest->context.profile();
    return VK_SUCCESS;
}
EXPORT void malevkClose(malevk::Profile* profile){
    if(!profile||!profile->cmd)return;
    auto ctx=reinterpret_cast<char*>(profile->cmd);
    delete reinterpret_cast<Guest*>(ctx-offsetof(Guest,context));
    *profile={};
}
