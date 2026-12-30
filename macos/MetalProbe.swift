import MetalKit
import CoreImage

// Offscreen capture of the exact layer stream used by the macOS viewer.
@main struct MetalProbe {
    static func main(){
        let path=CommandLine.arguments[1],desktop=CommandLine.arguments[2]=="desktop"
        let file=URL(fileURLWithPath:CommandLine.arguments[3])
        let fast=CommandLine.arguments.contains("--performance")
        let tablet=CommandLine.arguments.contains("--tablet")
        let hd=CommandLine.arguments.contains("--1080p")
        let w=tablet ? (desktop ? 1280:800):hd ? (desktop ? 1920:1080):fast ? (desktop ? 896:384):(desktop ? 1600:720)
        let h=tablet ? (desktop ? 800:1280):hd ? (desktop ? 1080:1920):fast ? (desktop ? 560:768):(desktop ? 1000:1440)
        guard let device=MTLCreateSystemDefaultDevice(),let renderer=LayerRenderer(device) else {exit(1)}
        let desc=MTLTextureDescriptor.texture2DDescriptor(pixelFormat:.bgra8Unorm,width:w,height:h,mipmapped:false)
        desc.usage=[.shaderRead,.renderTarget]
        desc.storageMode = .shared
        let texture=device.makeTexture(descriptor:desc)!
        let context=CIContext(mtlDevice:device)
        var addr=sockaddr_un()
        addr.sun_family=sa_family_t(AF_UNIX)
        guard path.utf8.count<104 else {exit(2)}
        withUnsafeMutableBytes(of:&addr.sun_path){$0.copyBytes(from:Array(path.utf8)+[0])}
        let fd=socket(AF_UNIX,SOCK_STREAM,0)
        guard withUnsafePointer(to:&addr,{p in p.withMemoryRebound(to:sockaddr.self,capacity:1){connect(fd,$0,socklen_t(MemoryLayout<sockaddr_un>.size))}})==0 else {exit(3)}
        if let i=CommandLine.arguments.firstIndex(of:"--hz"),i+1<CommandLine.arguments.count,let hz=Int32(CommandLine.arguments[i+1]){
            _=[Int32(-1),1,hz,0].withUnsafeBytes {Darwin.send(fd,$0.baseAddress!,16,0)}
        }
        var next=0.0, count=0
        var saved = 0
        func capture() {
            guard let image=CIImage(mtlTexture:texture,options:nil) else {exit(5)}
            do {
                let data = context.pngRepresentation(of:image.oriented(.downMirrored),format:.RGBA8,colorSpace:CGColorSpaceCreateDeviceRGB())
                guard let data = data else {exit(5)}
                try data.write(to:file, options:.atomic)
                saved = count
            } catch {
                print("Capture failed",error)
                exit(5)
            }
        }
        let start=ProcessInfo.processInfo.systemUptime
        var epoch=0.0,base=0
        var previous=[GuestLayer](),changed=0
        let surfaces=SurfacePool(device)
        while let frame=GuestLayer.receive(fd,width:w,height:h,pool:surfaces) {
            autoreleasepool {
                let cmd=renderer.render(frame,size:SIMD2(Float(w),Float(h)),target:texture)!
                cmd.waitUntilCompleted()
                guard cmd.status == .completed else {exit(4)}
                count+=1
                if previous.count != frame.count || !zip(previous,frame).allSatisfy({$0.fields==$1.fields && $0.data==$1.data}) {
                    changed+=1
                }
                previous=frame
                let now=ProcessInfo.processInfo.systemUptime-start
                if now-epoch>=2 {
                    print("Metal FPS",Double(count-base)/(now-epoch),"frames",count-base,
                          "seconds",now-epoch,"shared layers in last frame",frame.filter{$0.shared != nil}.count)
                    print("Distinct guest FPS",Double(changed)/(now-epoch),"changed frames",changed)
                    changed=0
                    epoch=now
                    base=count
                }
                if count <= 2 || now>=next {
                    capture()
                    print("Metal",device.name,Int(now),"seconds",count,"frames")
                    fflush(stdout)
                    next=now+5
                }
            }
        }
        if count != saved { capture() }
        close(fd)
        print("Metal frames received",count)
    }
}
