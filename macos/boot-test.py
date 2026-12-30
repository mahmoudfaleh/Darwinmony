"""Boot a disposable overlay, sample QEMU's scanout and report actual init milestones."""
from pathlib import Path
import argparse, json, os, socket, subprocess, tempfile, time
p = argparse.ArgumentParser()
p.add_argument('profile', choices=['desktop','phone'])
p.add_argument('--seconds',type=int,default=180)
p.add_argument('--ram',type=int,default=6)
p.add_argument('--base',type=Path)
p.add_argument('--output',type=Path,required=True)
p.add_argument('--app',type=Path,default=Path('/Applications/Darwinmony.app'))
p.add_argument('--metal-probe',type=Path)
p.add_argument('--local-setup',action='store_true',help='Set local first-run flags for an existing primary account in the test overlay')
p.add_argument('--local-english',action='store_true',help='Request English during unfinished local Phone setup')
p.add_argument('--diagnostic',action='store_true')
p.add_argument('--wifi',action='store_true')
resolution=p.add_mutually_exclusive_group()
resolution.add_argument('--performance',action='store_true')
resolution.add_argument('--tablet',action='store_true')
resolution.add_argument('--1080p',dest='hd',action='store_true')
p.add_argument('--hz',type=int,default=100,choices=range(1,121),metavar='1-120')
args=p.parse_args()
desktop=args.profile=='desktop'
name='MateBook-105' if desktop else 'Pura-107'
base=args.base or Path('/Volumes/Files/Droidmony/Images')/(name+'.qcow2')
assert base.is_file(),base
out=args.output.resolve()
out.mkdir(exist_ok=True,parents=True)
r=args.app/'Contents/Resources'
log=out/'serial.log'
disk=out/'test.qcow2'
if not disk.exists():
    size=json.loads(subprocess.check_output(['qemu-img','info','--output=json',str(base)]))['virtual-size']
    subprocess.run(['qemu-img','create','-f','qcow2','-b',str(base.resolve()),'-F','raw' if base.suffix=='.raw' else 'qcow2',disk,str(max(32<<30,size))],check=True)
w,h=(1600,1000) if desktop else (720,1440)
if args.performance: w,h=(896,560) if desktop else (384,768)
if args.tablet: w,h=(1280,800) if desktop else (800,1280)
if args.hd: w,h=(1920,1080) if desktop else (1080,1920)
with tempfile.TemporaryDirectory(dir='/tmp') as temp, log.open('wb') as stream:
    monitor=temp+'/qmp'
    params='console=ttyAMA0 quiet panic=1 container=1 grow=1 profile='+args.profile
    if args.tablet: params+=' tablet=1'
    if args.hd: params+=' display1080=1'
    if args.performance: params+=' fastdisplay=1'
    if args.wifi: params+=' wifi=1'
    if args.local_setup: params+=' local_setup=1'
    if args.local_setup and args.local_english: params+=' local_english=1'
    if args.diagnostic: params+=' diagnostic=1'
    cmd=['qemu-system-aarch64','-machine','virt','-accel','hvf','-cpu','host',
         '-global','virtio-mmio.force-legacy=false','-m',str(args.ram)+'G','-smp',str(min(6,max(2,(os.cpu_count() or 4)-2))),
         '-kernel',r/'linux','-initrd',r/'initrd','-append',params,
         '-display','none','-device',f'virtio-gpu-device,xres={w},yres={h}',
         '-device','virtio-keyboard-device','-device','virtio-mouse-device',
         '-drive','file='+str(disk)+',format=qcow2,if=none,id=root',
         '-device','virtio-blk-device,drive=root','-serial','stdio','-monitor','none',
         '-qmp','unix:'+monitor+',server=on,wait=off','-no-reboot']
    cmd+=['-netdev','user,id=wifi,ipv6=off','-device','virtio-net-device,netdev=wifi'] if args.wifi else ['-nic','none']
    probe=None
    if args.metal_probe:
        video=temp+'/video'
        cmd+=['-device','virtio-serial-device','-chardev','socket,id=video,path='+video+',server=on,wait=off','-device','virtserialport,chardev=video,name=darwinmony.frames']
    proc=subprocess.Popen(cmd,stdin=subprocess.PIPE,stdout=stream,stderr=subprocess.STDOUT)
    try:
        start=time.monotonic()
        while not Path(monitor).exists() and proc.poll() is None and time.monotonic()-start<15: time.sleep(.1)
        if args.metal_probe:
            while not Path(video).exists() and proc.poll() is None and time.monotonic()-start<15: time.sleep(.01)
            probe=subprocess.Popen([args.metal_probe.resolve(),video,args.profile,out/'metal.png']+(['--performance'] if args.performance else ['--1080p'] if args.hd else ['--tablet'] if args.tablet else [])+['--hz',str(args.hz)])
        conn=socket.socket(socket.AF_UNIX)
        conn.settimeout(20)
        conn.connect(monitor)
        f=conn.makefile('rwb',buffering=0)
        def request(method,**arguments):
            f.write(json.dumps(dict(execute=method,arguments=arguments)).encode()+b'\n')
            while True:
                response=json.loads(f.readline())
                if 'return' in response:return response['return']
                if 'error' in response:raise RuntimeError(response)
        request('qmp_capabilities')
        print('RAM',request('query-memory-size-summary'),flush=True)
        next_frame=8
        while proc.poll() is None:
            age=time.monotonic()-start
            if probe and probe.poll() is not None: break
            if not probe and (age>=next_frame or age>=args.seconds):
                frame=out/'display.ppm'
                request('screendump',filename=str(frame))
                data=frame.read_bytes().split(b'\n',3)[-1]
                print(round(age),'seconds, sampled colors',len(set(data[::1203])),flush=True)
                next_frame=age+30
            if age>=args.seconds or (out/'stop-test').exists(): break
            time.sleep(1)
    finally:
        if proc.poll() is None:
            proc.stdin.write(b'shutdown\n')
            proc.stdin.flush()
            try: proc.wait(timeout=12)
            except subprocess.TimeoutExpired:
                proc.terminate()
                proc.wait(timeout=10)
        if probe: print("Metal capture status",probe.wait(timeout=10))
text=log.read_text(errors='replace').replace('<6>', '\n<6>').replace('<4>', '\n<4>')
for marker in ('Starting HarmonyOS init','Display listening','Display connected','First display submission','First Metal submission','All boot events are fired'):
    print(marker,marker in text)
print('Ready signals:',[s for s in text.splitlines() if 'Handle set param' in s and ('bootevent.lockscreen.ready' in s or 'bootevent.launcher.ready' in s)][:3])
