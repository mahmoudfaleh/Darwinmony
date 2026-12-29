import MetalKit
import CoreImage

// Offscreen capture of the exact layer stream used by the macOS viewer.
@main struct MetalProbe {
    static func main(){
        let path=CommandLine.arguments[1],desktop=CommandLine.arguments[2]=="desktop"
        let file=URL(fileURLWithPath:CommandLine.arguments[3])
        let w=desktop ? 1600:720,h=desktop ? 1000:1440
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
        var next=0.0, count=0
        let start=ProcessInfo.processInfo.systemUptime
        while let frame=GuestLayer.receive(fd,width:w,height:h) {
            autoreleasepool {
                let cmd=renderer.render(frame,size:SIMD2(Float(w),Float(h)),target:texture)!
                cmd.waitUntilCompleted()
                guard cmd.status == .completed else {exit(4)}
                count+=1
                let now=ProcessInfo.processInfo.systemUptime-start
                if now>=next {
                    if let image=CIImage(mtlTexture:texture,options:nil) {
                        try! context.writePNGRepresentation(of:image.oriented(.downMirrored),to:file,format:.RGBA8,colorSpace:CGColorSpaceCreateDeviceRGB())
                    }
                    print("Metal",device.name,Int(now),"seconds",count,"frames")
                    fflush(stdout)
                    next=now+5
                }
            }
        }
        close(fd)
        print("Metal frames received",count)
    }
}
