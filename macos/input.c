// Relay only the VM's virtio events into Droidmony's guest input pipes.
#include <linux/input.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include <unistd.h>

int main(void) {
    struct pollfd sources[16];
    int targets[16],n=0;
    for(int i=0;i<16;i++) {
        char path[80],name[128]={};
        snprintf(path,sizeof path,"/dev/input/event%d",i);
        int fd=open(path,O_RDONLY|O_NONBLOCK);
        if(fd<0)continue;
        ioctl(fd,EVIOCGNAME(sizeof name),name);
        unsigned long bits=0;
        ioctl(fd,EVIOCGBIT(0,sizeof bits),&bits);
        if(!(bits&(1ul<<EV_KEY))){close(fd);continue;}
        int target=(bits&(1ul<<EV_REL))?3:2;
        snprintf(path,sizeof path,"/root/dev/input/event%d",target);
        int out=open(path,O_RDWR|O_NONBLOCK);
        if(out<0){close(fd);continue;}
        int clock=CLOCK_MONOTONIC;
        ioctl(fd,EVIOCSCLOCKID,&clock);
        sources[n]=(struct pollfd){fd,POLLIN,0};
        targets[n++]=out;
        printf("Guest input %s -> event%d\n",name,target);
    }
    fflush(stdout);
    if(!n)return 1;
    for(;;){
        if(poll(sources,n,-1)<0)return 1;
        for(int i=0;i<n;i++)if(sources[i].revents){
            struct input_event events[64];
            ssize_t count=read(sources[i].fd,events,sizeof events);
            if(count<=0)return 1;
            if(write(targets[i],events,count)<0)perror("input queue");
        }
    }
}
