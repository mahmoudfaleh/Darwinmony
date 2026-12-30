// A clock of our own for fences on Arm's Mali driver (/dev/mali0, "kbase").
// CSF GPUs (Mali-G310, G610, G710 and later) use the kernel's KCPU queues (wait for a number in shared memory, finish a sync file).
// Job Manager GPUs (Bifrost, e.g. Mali-G76 in Kirin 990) have no KCPU queue. There a small soft-event job waits in the kernel,
// a following SOFT_FENCE_TRIGGER job turns its completion into a real sync_file, and kb_done() wakes it with KBASE_IOCTL_SOFT_EVENT_UPDATE.
// Interface: Linux' uapi of mali_kbase (GPL-2.0 WITH Linux-syscall-note), written down here as far as it is used.
#pragma once
#include <stdint.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <poll.h>
struct KbVersion { uint16_t major,minor; }; struct KbFlags { uint32_t flags; }; union KbAlloc { struct { uint64_t pages,commit,extension,flags; } in; struct { uint64_t flags,va; } out; }; struct KbQueue { uint8_t id,pad[7]; };
struct KbCommand { uint8_t type,pad[7]; uint64_t arg; uint32_t n,flags; }; struct KbEnqueue { uint64_t at; uint32_t n; uint8_t id,pad[3]; }; struct KbWait { uint64_t at,value; uint8_t op,type,pad[6]; }; struct KbFence { int fd,stream; };
enum { KB_JM_SLOTS=128 };
struct KbJmSlot { uint64_t seq; uint8_t state,atom1,atom2; };   // state: 0 free, 1 waiting for kb_done, 2 event set / waiting for its two events to be read
struct Kbase { int fd=-1; volatile uint64_t*at=nullptr; uint8_t queue=0; int step=0; bool jm=false; int stream=-1; uint8_t*ev=nullptr; KbJmSlot slot[KB_JM_SLOTS]; uint8_t atom_busy[256]; uint64_t jm_done_seq=0; uint32_t jm_stride=0; };
struct KbStream { char name[32]; };
struct KbSoftEvent { uint64_t event; uint32_t status,flags; };
struct KbJmSubmit { uint64_t addr; uint32_t atoms,stride; };
struct KbAtom { uint64_t jc; uint64_t udata[2]; uint64_t extres; uint16_t nr_extres,jit; uint8_t pre[4]; uint8_t atom,prio,dev,jslot; uint32_t core_req; uint8_t renderpass,pad[15]; };
static_assert(sizeof(KbAtom)==64,"kbase JM atom layout");
struct KbAtomPair { uint64_t seq_nr; KbAtom atom; }; static_assert(sizeof(KbAtomPair)==72,"kbase JM atom v3 layout");
static int kb_jm_update(Kbase&k,unsigned i,uint32_t status){ KbSoftEvent e={(uint64_t)(uintptr_t)(k.ev+i),status,0}; int r; do r=ioctl(k.fd,_IOW(0x80,28,KbSoftEvent),&e); while(r&&errno==EINTR); return r; }
// Try Huawei's 72-byte atom layout (with seq_nr) first, falling back to standard 64-byte kbase JM atoms on EINVAL.
static bool kb_jm_submit(Kbase&k,const KbAtom*atoms,uint32_t count){
  auto run=[&](uint32_t stride)->bool{
    KbAtomPair w[2];
    const void*ptr=atoms;
    if(stride==sizeof(KbAtomPair)){ memset(w,0,sizeof w); for(uint32_t i=0;i<count;i++)w[i].atom=atoms[i]; ptr=w; }
    KbJmSubmit sub={(uint64_t)(uintptr_t)ptr,count,stride};
    int r; do r=ioctl(k.fd,_IOW(0x80,2,KbJmSubmit),&sub); while(r&&errno==EINTR);
    return !r;
  };
  if(k.jm_stride)return run(k.jm_stride);
  if(run(sizeof(KbAtomPair))){ k.jm_stride=sizeof(KbAtomPair); return true; }
  if(errno==EINVAL&&run(sizeof(KbAtom))){ k.jm_stride=sizeof(KbAtom); return true; }
  return false;
}
static void kb_jm_drain(Kbase&k){ for(int i=0;i<512;i++){ pollfd p={k.fd,POLLIN,0}; if(poll(&p,1,0)<=0)break; uint8_t e[24]; if(read(k.fd,e,sizeof e)!=(ssize_t)sizeof e)break; uint8_t a=e[4]; if(a&&a<255)k.atom_busy[a]=0; } }
// Reclaim slots whose wait and trigger atoms have both finished and whose two completion records were read. Resetting the event byte is
// only safe then: a waiting atom still half-finished would otherwise see 0 again and wait forever.
static void kb_jm_reap(Kbase&k){ kb_jm_drain(k); for(unsigned i=0;i<KB_JM_SLOTS;i++){ KbJmSlot&s=k.slot[i]; if(s.state==2&&!k.atom_busy[s.atom1]&&!k.atom_busy[s.atom2]){ kb_jm_update(k,i,0); s.state=0; s.seq=0; s.atom1=s.atom2=0; } } }
static int kb_jm_fence(Kbase&k,uint64_t seq){
  kb_jm_reap(k);
  if(seq<=k.jm_done_seq){ int a=0; for(int x=1;x<255;x++)if(!k.atom_busy[x]){ a=x; break; } if(!a)return -1; KbAtom w; memset(&w,0,sizeof w); KbFence f={-1,k.stream}; w.jc=(uint64_t)(uintptr_t)&f; w.atom=(uint8_t)a; w.core_req=0x202; if(!kb_jm_submit(k,&w,1))return -1; k.atom_busy[a]=1; return f.fd; }
  int si=-1; for(unsigned i=0;i<KB_JM_SLOTS;i++)if(!k.slot[i].state){ si=(int)i; break; }
  int a1=0,a2=0; for(int a=1;a<255;a++)if(!k.atom_busy[a]){ if(!a1)a1=a; else { a2=a; break; } }
  if(si<0||!a1||!a2)return -1;
  KbAtom w[2]; memset(w,0,sizeof w); KbFence f={-1,k.stream};
  w[0].jc=(uint64_t)(uintptr_t)(k.ev+si); w[0].atom=(uint8_t)a1; w[0].core_req=0x205;        // SOFT_EVENT_WAIT on this slot's byte
  w[1].jc=(uint64_t)(uintptr_t)&f; w[1].atom=(uint8_t)a2; w[1].core_req=0x202;                 // SOFT_FENCE_TRIGGER -> real sync_file
  w[1].pre[0]=(uint8_t)a1; w[1].pre[1]=2;                                                      // ORDER dependency on the wait job
  if(!kb_jm_submit(k,w,2))return -1;
  k.atom_busy[a1]=k.atom_busy[a2]=1;
  KbJmSlot&s=k.slot[si]; s.seq=seq; s.state=1; s.atom1=(uint8_t)a1; s.atom2=(uint8_t)a2;
  return f.fd;
}
static void kb_jm_done(Kbase&k,uint64_t seq){ if(seq>k.jm_done_seq)k.jm_done_seq=seq; for(unsigned i=0;i<KB_JM_SLOTS;i++){ KbJmSlot&s=k.slot[i]; if(s.state==1&&s.seq<=seq&&!kb_jm_update(k,i,1))s.state=2; } }
static bool kb_start(Kbase&k){ k.step=0; k.jm=false; k.stream=-1; k.ev=nullptr; k.jm_stride=0; int fd=open("/dev/mali0",O_RDWR|O_CLOEXEC); if(fd<0){ k.step=1; return false; } auto fail=[&](int s){ int e=errno; k.step=s; close(fd); errno=e; return false; };
  KbVersion v={0,0}; if(ioctl(fd,_IOWR(0x80,52,KbVersion),&v)){
    // Job Manager: check its version, then build the user-triggerable sync_file path.
    v={0,0}; if(ioctl(fd,_IOWR(0x80,0,KbVersion),&v)||v.major!=11)return fail(2);
    KbFlags ff={0}; if(ioctl(fd,_IOW(0x80,1,KbFlags),&ff))return fail(3);
    long page=sysconf(_SC_PAGESIZE); if(page<=0)page=4096;
    if(mmap(nullptr,(size_t)page,PROT_NONE,MAP_SHARED,fd,3*page)==MAP_FAILED)return fail(4);
    KbStream sc; memset(&sc,0,sizeof sc); memcpy(sc.name,"msh",4); long r=ioctl(fd,_IOW(0x80,24,KbStream),&sc); if(r<0)r=ioctl(fd,_IOW(0x80,18,KbStream),&sc); if(r<0)return fail(5);
    int stream=(int)r; KbAlloc a; memset(&a,0,sizeof a); a.in.pages=a.in.commit=(uint64_t)page/4096; a.in.flags=0xFul|(1ul<<11)|(1ul<<13); // CPU/GPU RW, coherent local, same VA
    if(ioctl(fd,_IOWR(0x80,5,KbAlloc),&a)){ int e=errno; close(stream); errno=e; return fail(6); }
    void*p=mmap(nullptr,(size_t)page,PROT_READ|PROT_WRITE,MAP_SHARED,fd,(off_t)a.out.va); if(p==MAP_FAILED){ int e=errno; close(stream); errno=e; return fail(7); }
    memset(p,0,(size_t)page); memset(k.slot,0,sizeof k.slot); memset(k.atom_busy,0,sizeof k.atom_busy);
    k.ev=(uint8_t*)p; k.stream=stream; k.jm=true; k.jm_done_seq=0; k.fd=fd; return true;
  }
  KbFlags f={0}; if(ioctl(fd,_IOW(0x80,1,KbFlags),&f))return fail(3); // 52: the version question of drivers with a command stream; the older ones refuse it
  long page=sysconf(_SC_PAGESIZE); if(mmap(nullptr,(size_t)page,PROT_NONE,MAP_SHARED,fd,3*page)==MAP_FAILED)return fail(4);                          // has to be there before any memory is asked for
  KbAlloc a; memset(&a,0,sizeof a); a.in.pages=a.in.commit=(uint64_t)page/4096; a.in.flags=0xf|1<<13|1<<19; if(ioctl(fd,_IOWR(0x80,5,KbAlloc),&a))return fail(5); // read and written by both sides, the same address on both, for events
  void*p=mmap(nullptr,(size_t)page,PROT_READ|PROT_WRITE,MAP_SHARED,fd,(off_t)a.out.va); if(p==MAP_FAILED)return fail(6);
  KbQueue q; memset(&q,0,sizeof q); if(ioctl(fd,_IOR(0x80,45,KbQueue),&q))return fail(7); k.at=(volatile uint64_t*)p; k.at[0]=k.at[1]=0; k.queue=q.id; k.jm=false; k.fd=fd; return true; }
static bool kb_put(Kbase&k,KbCommand&c){ KbEnqueue e; memset(&e,0,sizeof e); e.at=(uint64_t)(uintptr_t)&c; e.n=1; e.id=k.queue; int r; do r=ioctl(k.fd,_IOW(0x80,47,KbEnqueue),&e); while(r&&errno==EINTR); return !r; } // the driver takes one at a time
// a fence that is finished once kb_done was told SEQ or more. The queue works in order, so the numbers must not fall; the caller holds a lock
static int kb_fence(Kbase&k,uint64_t seq){ if(k.jm)return kb_jm_fence(k,seq); KbWait w; memset(&w,0,sizeof w); w.at=(uint64_t)(uintptr_t)k.at; w.value=seq-1; w.op=1; w.type=1; KbCommand c; memset(&c,0,sizeof c); c.type=4; c.arg=(uint64_t)(uintptr_t)&w; c.n=1; if(!kb_put(k,c))return -1; // more than SEQ-1, 64 bits
  KbFence f={-1,-1}; memset(&c,0,sizeof c); c.type=0; c.arg=(uint64_t)(uintptr_t)&f; if(!kb_put(k,c))return -1; return f.fd; }
static void kb_done(Kbase&k,uint64_t seq){ if(k.jm){ kb_jm_done(k,seq); return; } __atomic_store_n((uint64_t*)k.at,seq,__ATOMIC_SEQ_CST); ioctl(k.fd,_IO(0x80,44)); }
