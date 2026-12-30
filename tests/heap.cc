// Build with the Android NDK's aarch64-linux-android31-clang++ -Iprotocol -Idrivers
// -static-libstdc++ tests/heap.cc. Run on a phone with DMA heaps or ION.
#include "display/gralloc.cc"
extern "C" int HiLogPrint(int,int,unsigned,const char*,const char*,...){ return 0; }
int main(){
  for(u64 size=4096;size<=16777216;size*=4){
    int fd=heap_alloc(size-1);
    if(fd<0){ perror("heap_alloc"); return 1; }
    if(fcntl(fd,F_GETFD)!=FD_CLOEXEC)return 2;
    auto*p=(volatile u8*)mmap(nullptr,size,PROT_READ|PROT_WRITE,MAP_SHARED,fd,0);
    if(p==MAP_FAILED){ perror("mmap"); return 3; }
    cpu_sync(fd,false); p[size-1]=42; cpu_sync(fd,true);
    cpu_sync(fd,false); bool ok=p[size-1]==42; cpu_sync(fd,true);
    munmap((void*)p,size); close(fd);
    if(!ok)return 4;
  }
  Buffers b; BufferHandle*h=nullptr;
  if(b.AllocMem({1080,2280,0,12,0},h)!=OK||!b.Mmap(*h))return 5;
  u8 value=42; Vec<u8> in={&value,&value+1,&value+1},out={};
  if(b.SetMetadata(*h,1,in)!=OK||b.GetMetadata(*h,1,out)!=OK||out.size()!=1||*out.b!=value)return 6;
  ::operator delete(out.b); b.FreeMem(*h);
  puts("heap buffers OK");
}
