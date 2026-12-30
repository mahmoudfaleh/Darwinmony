import AppKit
import MetalKit
import AVFoundation

// Consume Droidmony's PCM frames, never microphone input. A slow audio
// device must not stall the socket reader or accumulate unbounded latency.
final class GuestSound {
    private let engine=AVAudioEngine()
    private let player=AVAudioPlayerNode()
    private let slots=DispatchSemaphore(value:10)
    private var rate:UInt32=0
    private var retryAfter=0.0
    var enabled=true
    private(set) var received=0
    init(){engine.attach(player)}
    deinit {player.stop();engine.stop()}
    static func buffer(_ data:Data,rate:UInt32,layout:UInt32)->AVAudioPCMBuffer? {
        let channels=Int(layout>>8),kind=layout&255
        guard (1...8).contains(channels),(1...4).contains(kind),(8000...192000).contains(rate) else{return nil}
        let bytes=kind==1 ? 2:kind==3 ? 3:4
        let stride=channels*bytes,frames=data.count/stride
        guard frames>0,frames<=Int(rate)/10,data.count==frames*stride,
              let format=AVAudioFormat(standardFormatWithSampleRate:Double(rate),channels:2),
              let result=AVAudioPCMBuffer(pcmFormat:format,frameCapacity:AVAudioFrameCount(frames)),
              let samples=result.floatChannelData else{return nil}
        result.frameLength=AVAudioFrameCount(frames)
        data.withUnsafeBytes { (p:UnsafeRawBufferPointer) in
            for i in 0..<frames {
                for channel in 0..<2 {
                    let off=i*stride+min(channel,channels-1)*bytes
                    let sample:Float
                    switch kind {
                    case 1: sample=Float(p.loadUnaligned(fromByteOffset:off,as:Int16.self))/32768
                    case 2: sample=p.loadUnaligned(fromByteOffset:off,as:Float.self)
                    case 3:
                        let x=Int32(p[off])<<8 | Int32(p[off+1])<<16 | Int32(p[off+2])<<24
                        sample=Float(x)/2147483648
                    default: sample=Float(p.loadUnaligned(fromByteOffset:off,as:Int32.self))/2147483648
                    }
                    samples[channel][i]=sample.isFinite ? min(1,max(-1,sample)):0
                }
            }
        }
        return result
    }
    func accept(_ data:Data,rate:UInt32,layout:UInt32) {
        guard let pcm=Self.buffer(data,rate:rate,layout:layout) else{return}
        received+=1
        guard enabled,ProcessInfo.processInfo.systemUptime>=retryAfter else{return}
        if self.rate != rate || !engine.isRunning {
            player.stop()
            engine.stop()
            engine.disconnectNodeOutput(player)
            engine.connect(player,to:engine.mainMixerNode,format:pcm.format)
            do {try engine.start()} catch {
                retryAfter=ProcessInfo.processInfo.systemUptime+5
                print("Playback unavailable",error)
                return
            }
            self.rate=rate
            player.play()
            print("Mac playback started",rate)
        }
        guard slots.wait(timeout:.now()) == .success else{return}
        player.scheduleBuffer(pcm,completionCallbackType:.dataPlayedBack){ [slots] _ in slots.signal() }
    }
}


// Per-connection state. Only the socket reader touches the reconstruction
// queue. A completed snapshot stays immutable until Metal releases it.
final class FrameRestore {
    typealias Create = @convention(c) (UInt32,UInt32)->OpaquePointer?
    typealias Apply = @convention(c) (OpaquePointer,UnsafeRawPointer?,UInt32,UnsafeMutableRawPointer)->Int32
    typealias Destroy = @convention(c) (OpaquePointer)->Void
    private static let library:UnsafeMutableRawPointer? = {
        let path=ProcessInfo.processInfo.environment["DARWINMONY_RESTORE"] ??
            Bundle.main.bundlePath+"/Contents/Frameworks/Restore.dylib"
        return dlopen(path,RTLD_NOW|RTLD_LOCAL)
    }()
    private var context:OpaquePointer?
    private var apply:Apply?
    private var destroy:Destroy?
    private var previous=Data()
    private var size=0
    private var attempted=false
    deinit { if let context {destroy?(context)} }
    func decode(_ packet:Data,_ w:Int,_ h:Int,_ ptr:UnsafeMutableRawPointer)->Bool {
        if !attempted {
            attempted=true
            size=w*h*4
            if let lib=Self.library,let create=dlsym(lib,"restore_create"),
               let run=dlsym(lib,"restore_apply"),let free=dlsym(lib,"restore_destroy") {
                apply=unsafeBitCast(run,to:Apply.self)
                destroy=unsafeBitCast(free,to:Destroy.self)
                context=unsafeBitCast(create,to:Create.self)(UInt32(w),UInt32(h))
            }
        }
        guard size==w*h*4 else {return false}
        return packet.withUnsafeBytes { (b:UnsafeRawBufferPointer) in
            let groups=b.count/1028
            if let context,let apply {
                return apply(context,b.baseAddress,UInt32(groups),ptr)==1
            }
            if previous.isEmpty {previous=Data(count:size)}
            return previous.withUnsafeMutableBytes { (out:UnsafeMutableRawBufferPointer) in
                var last = -1
                for i in 0..<groups {
                    let index=Int(b.loadUnaligned(fromByteOffset:i*1028,as:UInt32.self))
                    guard index>last,index<size/1024 else {return false}
                    last=index
                    memcpy(out.baseAddress!+index*1024,b.baseAddress!+i*1028+4,1024)
                }
                memcpy(ptr,out.baseAddress!,size)
                return true
            }
        }
    }
}

// On Apple silicon read straight into GPU-visible memory. The command
// buffer holds each surface until the GPU has finished sampling it.
final class SurfacePool: @unchecked Sendable {
    let device:MTLDevice
    let restore=FrameRestore()
    let sound=GuestSound()
    private let lock=NSLock()
    private var idle=[MTLTexture]()
    private var bytes=0
    init(_ device:MTLDevice){self.device=device}
    func acquire(_ w:Int,_ h:Int,_ stride:Int)->MTLTexture? {
        let format=MTLPixelFormat.rgba8Unorm
        guard device.hasUnifiedMemory,w>0,h>0,stride>=4*w,stride*h>=4096,
              stride % device.minimumLinearTextureAlignment(for:format)==0 else {return nil}
        lock.lock()
        if let i=idle.firstIndex(where:{$0.width==w && $0.height==h && $0.bufferBytesPerRow==stride}){
            let texture=idle.remove(at:i)
            bytes-=stride*h
            lock.unlock()
            return texture
        }
        lock.unlock()
        guard let buffer=device.makeBuffer(length:stride*h,options:.storageModeShared) else {return nil}
        let d=MTLTextureDescriptor.texture2DDescriptor(pixelFormat:format,width:w,height:h,mipmapped:false)
        d.storageMode = .shared
        d.usage = .shaderRead
        return buffer.makeTexture(descriptor:d,offset:0,bytesPerRow:stride)
    }
    func recycle(_ texture:MTLTexture) {
        let size=texture.bufferBytesPerRow*texture.height
        lock.lock()
        defer {lock.unlock()}
        if idle.count<6 && bytes+size<=48*1024*1024 {
            idle.append(texture)
            bytes+=size
        }
    }
}

// A dedicated virtio port carries little-endian layer descriptions and pixels.
// Validate each message independently before asking Metal to upload it.
struct GuestLayer {
    let fields: [UInt32]
    let data: Data
    var shared: MTLTexture? = nil
    var width: Int { Int(fields[12]) }
    var height: Int { Int(fields[13]) }
    var stride: Int { Int(fields[14]) }
    var format: MTLPixelFormat {
        switch fields[15] {
        case 3: return .b5g6r5Unorm
        case 34: return .rgb10a2Unorm
        case 39: return .rgba16Float
        default: return .rgba8Unorm
        }
    }
    static func receive(_ fd:Int32, width:Int, height:Int, pool:SurfacePool?=nil) -> [GuestLayer]? {
        func readAll(_ p:UnsafeMutableRawPointer,_ n:Int)->Bool {
            var pos=0
            while pos<n {
                let count=Darwin.read(fd,p.advanced(by:pos),n-pos)
                if count<0 && errno==EINTR {continue}
                if count<=0 {return false}
                pos+=count
            }
            return true
        }
        func readBytes(_ n:Int) -> Data? {
            if n==0 {return Data()}
            var bytes=Data(count:n)
            let ok=bytes.withUnsafeMutableBytes {readAll($0.baseAddress!,n)}
            return ok ? bytes:nil
        }
        func words(_ count:Int)->[UInt32]? {
            readBytes(count*4)?.withUnsafeBytes { b in
                (0..<count).map { b.loadUnaligned(fromByteOffset:4*$0,as:UInt32.self) }
            }
        }
        guard var head=words(4) else{return nil}
        while head[0]==0x444d4131 {
            guard head[3]>0,head[3]<=65536,let packet=readBytes(Int(head[3])) else{return nil}
            pool?.sound.accept(packet,rate:head[1],layout:head[2])
            guard let next=words(4) else{return nil}
            head=next
        }
        guard head[0]==0x444d3031, head[1]==width, head[2]==height, head[3]<=12 else { return nil }
        var layers=[GuestLayer](), budget=128*1024*1024
        for plane in 0..<head[3] {
            guard let f=words(16) else { return nil }
            let w=Int(f[12]),h=Int(f[13]),s=Int(f[14])
            let bpp=f[15]==3 ? 2 : f[15]==39 ? 8:4
            guard w<=8192,h<=8192,s>=w*bpp,s<=65536,s*h<=budget,Float(bitPattern:f[2]).isFinite else {return nil}
            budget-=s*h
            var patches:Data?
            if f[3] != 0 {
                guard plane==0,f[3]==1,f[15]==12,pool != nil,w==width,h==height,
                      s==w*4,s*h%1024==0,s*h>0,let n=words(1)?.first,
                      n<=min(65535,s*h/1024),let bytes=readBytes(Int(n)*1028) else {return nil}
                patches=bytes
            }
            func receivePixels(_ ptr:UnsafeMutableRawPointer)->Bool {
                if let patches,let pool {return pool.restore.decode(patches,w,h,ptr)}
                return readAll(ptr,s*h)
            }
            if f[15]==12,let pool,let texture=pool.acquire(w,h,s),let buffer=texture.buffer {
                let ptr=buffer.contents()
                guard receivePixels(ptr) else {return nil}
                let data=Data(bytesNoCopy:ptr,count:s*h,deallocator:.custom { _,_ in pool.recycle(texture) })
                layers.append(GuestLayer(fields:f,data:data,shared:texture))
            } else {
                var data=Data(count:s*h)
                if !data.isEmpty && !data.withUnsafeMutableBytes({receivePixels($0.baseAddress!)}) {return nil}
                if f[0]&1 != 0 || (w>0 && h>0) {layers.append(GuestLayer(fields:f,data:data))}
            }
        }
        return layers
    }
}

// Keep at most one undrawn frame while AppKit is busy. Each message
// describes a complete frame, so replacing a pending one is safe.
final class PendingFrame: @unchecked Sendable {
    private let lock=NSLock()
    private var value:[GuestLayer]?
    func offer(_ frame:[GuestLayer])->Bool {
        lock.lock()
        defer {lock.unlock()}
        let schedule=value == nil
        value=frame
        return schedule
    }
    func take()->[GuestLayer]? {
        lock.lock()
        defer {value=nil;lock.unlock()}
        return value
    }
}

// The GPU completion handler returns textures only after the last read.
private final class TexturePool: @unchecked Sendable {
    private let lock=NSLock()
    private var available=[MTLTexture]()
    private var bytes=0
    func take(_ device:MTLDevice,_ format:MTLPixelFormat,_ w:Int,_ h:Int)->MTLTexture? {
        lock.lock()
        if let i=available.firstIndex(where:{$0.pixelFormat==format && $0.width==w && $0.height==h}) {
            let texture=available.remove(at:i)
            bytes-=texture.allocatedSize
            lock.unlock()
            return texture
        }
        lock.unlock()
        let desc=MTLTextureDescriptor.texture2DDescriptor(pixelFormat:format,width:w,height:h,mipmapped:false)
        desc.storageMode = .shared
        desc.usage = .shaderRead
        return device.makeTexture(descriptor:desc)
    }
    func recycle(_ textures:[MTLTexture]) {
        lock.lock()
        defer {lock.unlock()}
        for texture in textures where texture.allocatedSize<=48*1024*1024 {
            while !available.isEmpty && (available.count>=12 || bytes+texture.allocatedSize>48*1024*1024) {
                bytes-=available.removeFirst().allocatedSize
            }
            available.append(texture)
            bytes+=texture.allocatedSize
        }
    }
}

final class LayerRenderer {
    private let pool=TexturePool()
    let device:MTLDevice
    let pipeline:MTLRenderPipelineState
    private var estimator:MTLComputePipelineState?
    private var vectors:MTLTexture?
    let queue:MTLCommandQueue
    static let source="""
    #include <metal_stdlib>
    using namespace metal;
    struct V {float4 position [[position]]; float2 uv;};
    struct Layer {uint flags,colour;float opacity;uint pad;int4 dst,crop;uint4 size;};
    vertex V vertexMain(uint id [[vertex_id]],constant Layer& l [[buffer(0)]],constant float2 &size [[buffer(1)]]) {
        float2 p=float2(id&1,id>>1);
        float2 xy=(float2(l.dst.xy)+p*float2(l.dst.zw))/size;
        V out;
        out.position=float4(xy.x*2-1,1-xy.y*2,0,1);
        switch((l.flags>>2)&3){
            case 1:p=float2(p.y,1-p.x);break;
            case 2:p=1-p;break;
            case 3:p=float2(1-p.y,p.x);break;
        }
        out.uv=float2(l.crop.xy)+p*float2(l.crop.zw);
        return out;
    }
    // Estimate midpoint motion at 8-pixel intervals. Prefer zero for flat
    // areas and reject poor matches so new UI elements are never dragged.
    float cost(texture2d<float> a,texture2d<float> b,float2 p,float2 shift) {
        constexpr sampler s(coord::pixel,address::clamp_to_edge,filter::nearest);
        float error=0;
        for(int j=-1;j<=1;++j) for(int i=-1;i<=1;++i) {
            float2 uv=p+float2(i,j)*3;
            float3 delta=a.sample(s,uv-shift).rgb-b.sample(s,uv+shift).rgb;
            error+=dot(delta,delta);
        }
        return error+dot(shift,shift)*0.0003;
    }
    kernel void estimate(texture2d<float> a [[texture(0)]],texture2d<float> b [[texture(1)]],
                         texture2d<float,access::write> field [[texture(2)]],uint2 id [[thread_position_in_grid]]) {
        float2 p=float2(id)*8+4.5;
        float2 best=0;
        float zero=cost(a,b,p,best),lowest=zero;
        if(zero>0.0002) {
            for(int step=4;step>=1;step/=2) {
                float2 center=best;
                for(int j=-1;j<=1;j++) for(int i=-1;i<=1;i++) {
                    if(i==0&&j==0)continue;
                    float2 pos=center+float2(i,j)*step;
                    float score=cost(a,b,p,pos);
                    if(score<lowest){lowest=score;best=pos;}
                }
            }
        }
        float2 velocity=lowest<zero*0.65 && lowest<0.5 ? best*2 : float2(0);
        field.write(float4(velocity,0,0),id);
    }
    fragment float4 fragmentMain(V v [[stage_in]],constant Layer& l [[buffer(0)]],
            texture2d<float> pixels [[texture(0)]],texture2d<float> before [[texture(1)]],
            texture2d<float> field [[texture(2)]],constant float& t [[buffer(1)]]) {
        constexpr sampler samplePixel(coord::pixel, address::clamp_to_edge,filter::linear);
        float4 c=(l.flags&1) ? float4(as_type<uchar4>(l.colour))/255.0 : pixels.sample(samplePixel,v.uv);
        if(t<1) {
            float2 motion=field.sample(samplePixel,v.uv/8).xy;
            float4 prev=before.sample(samplePixel,v.uv-motion*t);
            float4 next=pixels.sample(samplePixel,v.uv+motion*(1-t));
            float3 diff=abs(prev.rgb-next.rgb);
            // Snap on discontinuities instead of ghosting text across a cut.
            c=mix(prev,next,max(diff.r,max(diff.g,diff.b))>0.32 ? step(0.5,t) : t);
        }
        if(l.flags&2)c.a=1;
        return c*clamp(l.opacity,0.0f,1.0f);
    }
    """
    init?(_ device:MTLDevice) {
        self.device=device
        guard let q=device.makeCommandQueue() else { return nil }
        queue=q
        do {
            let lib=try device.makeLibrary(source:Self.source,options:nil)
            let d=MTLRenderPipelineDescriptor()
            d.vertexFunction=lib.makeFunction(name:"vertexMain")
            d.fragmentFunction=lib.makeFunction(name:"fragmentMain")
            let a=d.colorAttachments[0]!
            a.pixelFormat = .bgra8Unorm
            a.isBlendingEnabled=true
            a.sourceRGBBlendFactor = .one
            a.sourceAlphaBlendFactor = .one
            a.destinationRGBBlendFactor = .oneMinusSourceAlpha
            a.destinationAlphaBlendFactor = .oneMinusSourceAlpha
            pipeline=try device.makeRenderPipelineState(descriptor:d)
            if let fn=lib.makeFunction(name:"estimate") {
                estimator=try? device.makeComputePipelineState(function:fn)
            }
        } catch { print(error);return nil }
    }
    func render(_ layers:[GuestLayer], size:SIMD2<Float>, target:MTLTexture, drawable:CAMetalDrawable?=nil, viewport:MTLViewport?=nil, previous:GuestLayer?=nil, phase:Float=1) -> MTLCommandBuffer? {
        let d=MTLRenderPassDescriptor()
        let out=d.colorAttachments[0]!
        out.texture=target
        out.clearColor=MTLClearColorMake(0,0,0,1)
        out.loadAction = .clear
        out.storeAction = .store
        guard let cmd=queue.makeCommandBuffer() else {return nil}
        var progress:Float=1
        if phase<1,let previous,let old=previous.shared,layers.count==1,
           layers[0].fields==previous.fields,let current=layers[0].shared,let estimator {
            let w=(current.width+7)/8,h=(current.height+7)/8
            if vectors?.width != w || vectors?.height != h {
                let desc=MTLTextureDescriptor.texture2DDescriptor(pixelFormat:.rg16Float,width:w,height:h,mipmapped:false)
                desc.usage=[.shaderWrite,.shaderRead]
                desc.storageMode = .private
                vectors=device.makeTexture(descriptor:desc)
            }
            if let vectors,let pass=cmd.makeComputeCommandEncoder(){
                pass.setComputePipelineState(estimator)
                pass.setTexture(old,index:0)
                pass.setTexture(current,index:1)
                pass.setTexture(vectors,index:2)
                pass.dispatchThreads(MTLSize(width:w,height:h,depth:1),threadsPerThreadgroup:MTLSize(width:8,height:8,depth:1))
                pass.endEncoding()
                progress=max(0,phase)
            }
        }
        guard let enc=cmd.makeRenderCommandEncoder(descriptor:d) else {return nil}
        enc.setRenderPipelineState(pipeline)
        if let viewport { enc.setViewport(viewport) }
        var resolution=size
        enc.setVertexBytes(&resolution,length:8,index:1)
        var textures=[MTLTexture]()
        var sharedData=[Data]()
        for layer in layers {
            let w=max(1,layer.width),h=max(1,layer.height)
            let tex:MTLTexture
            if let shared=layer.shared {
                tex=shared
                sharedData.append(layer.data)
            } else {
                guard let upload=pool.take(device,layer.format,w,h) else {continue}
                tex=upload
                textures.append(tex)
                if !layer.data.isEmpty {
                    layer.data.withUnsafeBytes {tex.replace(region:MTLRegionMake2D(0,0,w,h),mipmapLevel:0,withBytes:$0.baseAddress!,bytesPerRow:layer.stride)}
                }
            }
            enc.setFragmentTexture(tex,index:0)
            if progress<1,let previous {
                sharedData.append(previous.data)
                enc.setFragmentTexture(previous.shared,index:1)
                enc.setFragmentTexture(vectors,index:2)
            } else {
                enc.setFragmentTexture(tex,index:1)
                enc.setFragmentTexture(tex,index:2)
            }
            enc.setFragmentBytes(&progress,length:4,index:1)
            layer.fields.withUnsafeBytes {
                enc.setVertexBytes($0.baseAddress!,length:64,index:0)
                enc.setFragmentBytes($0.baseAddress!,length:64,index:0)
            }
            enc.drawPrimitives(type:.triangleStrip,vertexStart:0,vertexCount:4)
        }
        enc.endEncoding()
        if let drawable { cmd.present(drawable) }
        cmd.addCompletedHandler { [pool,textures,sharedData] _ in
            withExtendedLifetime(sharedData) {pool.recycle(textures)}
        }
        cmd.commit()
        return cmd
    }
}

// Delay by three ticks to sample both sides of a motion interval. Never
// invent movement across a stall, repeated picture, resize or layer change.
struct MotionQueue {
    struct Sample {
        let frame:[GuestLayer]
        let previous:GuestLayer?
        let phase:Float
    }
    private var queue=[(Double,[GuestLayer])]()
    var drained:Bool {queue.count<2}
    mutating func push(_ frame:[GuestLayer],at time:Double) {
        if let last=queue.last, time-last.0>0.065 {queue.removeAll()}
        if queue.count>=8 {queue.removeFirst()}
        queue.append((time,frame))
    }
    mutating func sample(at time:Double)->Sample? {
        let t=time-0.025
        while queue.count>1 && queue[1].0<=t {queue.removeFirst()}
        guard let a=queue.first else {return nil}
        if queue.count>1,t>a.0,a.1.count==1,queue[1].1.count==1,
           a.1[0].shared != nil, queue[1].1[0].shared != nil,
           a.1[0].fields==queue[1].1[0].fields {
            let b=queue[1]
            return Sample(frame:b.1,previous:a.1[0],phase:Float((t-a.0)/(b.0-a.0)))
        }
        return Sample(frame:a.1,previous:nil,phase:1)
    }
}

@MainActor final class MetalScreen: MTKView, NSWindowDelegate {
    let renderer:LayerRenderer
    let width:Int, height:Int
    let directory:URL
    var path:String { directory.appendingPathComponent("frame").path }
    var panel:NSWindow?
    var socketFD:Int32 = -1
    var stopping=false
    var captured=false
    var touching=false
    var track:Int32=1
    var powerPressed=false
    var held=Set<Int32>()
    var onClose:(()->Void)?
    var frameData=[GuestLayer]()
    private var count=0,first=0.0
    var guestName=""
    var pc:Bool {width>height}
    var args:[String] {
        ["-device","virtio-serial-device","-chardev","socket,id=video,path="+path+",server=on,wait=off",
         "-device","virtserialport,chardev=video,name=darwinmony.frames"]
    }
    let hd:Bool
    let tablet:Bool
    var audioEnabled=true
    private var loadingView:NSView?
    private var statusLabel:NSTextField?
    private var bootStep=0
    private var lastRate=0
    static func limit(_ rate:Double, fallback:Int)->Int {
        let hz=rate.isFinite && rate>=1 ? Int(min(120,rate).rounded()) : fallback
        return min(120,max(1,hz>0 ? hz:60))
    }
    func refreshMonitor(){
        guard let screen=panel?.screen ?? NSScreen.main else {return}
        let id=(screen.deviceDescription[NSDeviceDescriptionKey("NSScreenNumber")] as? NSNumber)?.uint32Value
        let rate=id.flatMap{CGDisplayCopyDisplayMode($0)?.refreshRate} ?? 0
        setRefresh(Self.limit(rate,fallback:screen.maximumFramesPerSecond))
    }
    func setRefresh(_ hz:Int){
        let rate=min(120,max(1,hz))
        preferredFramesPerSecond=rate
        guard socketFD>=0,rate != lastRate else{return}
        send(-1,1,Int32(rate))
        lastRate=rate
    }
    func windowDidChangeScreen(_ notification:Notification){refreshMonitor()}
    @objc private func displayChanged(_ notification:Notification){refreshMonitor()}
    func showLoading(){
        let box=NSView(frame:bounds)
        box.autoresizingMask=[.width,.height]
        box.wantsLayer=true
        box.layer?.backgroundColor=NSColor(calibratedWhite:0.065,alpha:1).cgColor
        let icon=NSImageView(image:NSApplication.shared.applicationIconImage)
        icon.imageScaling = .scaleProportionallyUpOrDown
        icon.widthAnchor.constraint(equalToConstant:82).isActive=true
        icon.heightAnchor.constraint(equalToConstant:82).isActive=true
        let name=NSTextField(labelWithString:guestName)
        name.font = .systemFont(ofSize:21,weight:.semibold)
        name.textColor = .white
        let label=NSTextField(labelWithString:"Starting the virtual machine…")
        label.textColor = NSColor(white:0.8,alpha:1)
        label.font = .systemFont(ofSize:13)
        statusLabel=label
        let spinner=NSProgressIndicator()
        spinner.style = .spinning
        spinner.controlSize = .small
        spinner.isIndeterminate=true
        spinner.appearance=NSAppearance(named:.darkAqua)
        spinner.startAnimation(nil)
        let line=NSStackView(views:[spinner,label])
        line.alignment = .centerY
        let stack=NSStackView(views:[icon,name,line])
        stack.orientation = .vertical
        stack.alignment = .centerX
        stack.spacing=12
        stack.translatesAutoresizingMaskIntoConstraints=false
        box.addSubview(stack)
        NSLayoutConstraint.activate([stack.centerXAnchor.constraint(equalTo:box.centerXAnchor),
                                     stack.centerYAnchor.constraint(equalTo:box.centerYAnchor)])
        addSubview(box)
        loadingView=box
    }
    func bootProgress(_ log:String){
        guard let statusLabel else {return}
        let steps=[("Darwinmony /","Starting Linux…"),("msh: ready","Preparing HarmonyOS…"),
                   ("Starting HarmonyOS init","Starting system services…"),("Display connected","Connecting the display…"),
                   ("bootevent.launcher.ready","Opening the launcher…"),("All boot events are fired","Waiting for the first picture…")]
        for (i,step) in steps.enumerated() where i+1>bootStep && log.contains(step.0) {
            bootStep=i+1
            statusLabel.stringValue=step.1
        }
    }
    static func hasPicture(_ frame:[GuestLayer])->Bool {
        for l in frame {
            if l.fields[0]&1 != 0 && l.fields[1]&0xffffff != 0 {return true}
            if l.data.withUnsafeBytes({ (p:UnsafeRawBufferPointer) in
                var hits=0
                // Ignore black scanout and a lone status strip during cold boot.
                for i in stride(from:(p.count/10)&(~3),to:max(0,p.count-3),by:196) {
                    if p[i]>8 || p[i+1]>8 || p[i+2]>8 {
                        hits+=1
                        if hits>=4 {return true}
                    }
                }
                return false
            }) {return true}
        }
        return false
    }
    private func dismissLoading(){
        loadingView?.removeFromSuperview()
        loadingView=nil
        statusLabel=nil
    }
    let fast:Bool
    let smooth:Bool
    private var motion=MotionQueue()
    init?(desktop:Bool,performance:Bool=false,smooth:Bool=false,hd:Bool=false,tablet:Bool=false) {
        self.tablet=tablet
        self.hd=hd
        self.smooth=smooth
        fast=performance
        guard let d=MTLCreateSystemDefaultDevice(), let r=LayerRenderer(d) else {return nil}
        renderer=r
        width=tablet ? (desktop ? 1280:800):hd ? (desktop ? 1920:1080):performance ? (desktop ? 896:384):(desktop ? 1600:720)
        height=tablet ? (desktop ? 800:1280):hd ? (desktop ? 1080:1920):performance ? (desktop ? 560:768):(desktop ? 1000:1440)
        directory=URL(fileURLWithPath:"/tmp/dm-"+UUID().uuidString)
        do {try FileManager.default.createDirectory(at:directory,withIntermediateDirectories:false,attributes:[.posixPermissions:0o700])}
        catch { return nil }
        super.init(frame:.zero,device:d)
        isPaused=true
        enableSetNeedsDisplay=true
        colorPixelFormat = .bgra8Unorm
        clearColor=MTLClearColorMake(0,0,0,1)
        (layer as? CAMetalLayer)?.displaySyncEnabled=true
        preferredFramesPerSecond=120
        (layer as? CAMetalLayer)?.maximumDrawableCount=3
    }
    required init(coder:NSCoder){fatalError()}
    override var acceptsFirstResponder:Bool {true}
    func launch(_ name:String,full:Bool) {
        guestName=name
        let rect=NSScreen.main?.visibleFrame.size ?? NSSize(width:1000,height:700)
        let scale=min(fast ? (pc ? 1600.0/896:720.0/384):1,(rect.height-105)/CGFloat(height),(rect.width-80)/CGFloat(width))
        let size=NSSize(width:CGFloat(width)*scale,height:CGFloat(height)*scale)
        let w=NSWindow(contentRect:NSRect(origin:.zero,size:size),styleMask:[.titled,.closable,.miniaturizable,.resizable],backing:.buffered,defer:false)
        panel=w
        w.isReleasedWhenClosed=false
        w.title=name+" · Starting HarmonyOS"
        w.backgroundColor = .black
        w.contentView=self
        w.contentAspectRatio=size
        w.delegate=self
        showLoading()
        w.center()
        NotificationCenter.default.addObserver(self,selector:#selector(displayChanged(_:)),name:NSApplication.didChangeScreenParametersNotification,object:nil)
        refreshMonitor()
        w.makeKeyAndOrderFront(nil)
        w.makeFirstResponder(self)
        if full { w.toggleFullScreen(nil) }
        connect(0)
    }
    func connect(_ attempt:Int) {
        if stopping {return}
        var a=sockaddr_un()
        a.sun_family=sa_family_t(AF_UNIX)
        let bytes=Array(path.utf8)+[UInt8(0)]
        withUnsafeMutableBytes(of:&a.sun_path) { b in b.copyBytes(from:bytes) }
        let fd=Darwin.socket(AF_UNIX,SOCK_STREAM,0)
        let status=withUnsafePointer(to:&a){ p in
            p.withMemoryRebound(to:sockaddr.self,capacity:1){Darwin.connect(fd,$0,socklen_t(MemoryLayout<sockaddr_un>.size))}
        }
        if status != 0 {
            if fd>=0 {Darwin.close(fd)}
            guard attempt<240 else {statusLabel?.stringValue="Display unavailable. Check Diagnostics.";panel?.title="Display unavailable"; return}
            DispatchQueue.main.asyncAfter(deadline:.now()+0.05){[weak self] in self?.connect(attempt+1)}
            return
        }
        var yes:Int32=1
        setsockopt(fd,SOL_SOCKET,SO_NOSIGPIPE,&yes,socklen_t(MemoryLayout<Int32>.size))
        socketFD=fd
        refreshMonitor()
        let surfaces=SurfacePool(renderer.device)
        surfaces.sound.enabled=audioEnabled
        let pending=PendingFrame()
        let w=width,h=height
        DispatchQueue.global(qos:.userInteractive).async { [weak self] in
            while let frame=GuestLayer.receive(fd,width:w,height:h,pool:surfaces) {
                if pending.offer(frame) {
                    DispatchQueue.main.async { [weak self] in
                        if let latest=pending.take() {self?.updateScreen(latest)}
                    }
                }
            }
            DispatchQueue.main.sync {
                self?.socketFD = -1
                if self?.stopping==false {self?.statusLabel?.stringValue="Display disconnected. Check Diagnostics.";self?.panel?.title="Guest display disconnected"}
            }
            Darwin.close(fd)
        }
    }
    func updateScreen(_ frame:[GuestLayer]){
        guard !stopping else{return}
        if loadingView != nil && Self.hasPicture(frame){dismissLoading()}
        if frame.count==frameData.count && zip(frame,frameData).allSatisfy({$0.fields==$1.fields && $0.data==$1.data}) {return}
        if smooth {
            motion.push(frame,at:ProcessInfo.processInfo.systemUptime)
            enableSetNeedsDisplay=false
            isPaused=false
        } else {
            needsDisplay=true
        }
        frameData=frame
        count+=1
    }
    override func draw(_ dirtyRect:NSRect){
        guard let drawable=currentDrawable else{return}
        let cw=CGFloat(drawable.texture.width),ch=CGFloat(drawable.texture.height)
        let ratio=min(cw/CGFloat(width),ch/CGFloat(height))
        let dw=CGFloat(width)*ratio,dh=CGFloat(height)*ratio
        let sample=smooth ? motion.sample(at:ProcessInfo.processInfo.systemUptime):nil
        guard renderer.render(sample?.frame ?? frameData,size:SIMD2(Float(width),Float(height)),target:drawable.texture,drawable:drawable,
            viewport:MTLViewport(originX:(cw-dw)*0.5,originY:(ch-dh)*0.5,width:dw,height:dh,znear:0,zfar:1),
            previous:sample?.previous,phase:sample?.phase ?? 1) != nil else{return}
        if smooth && motion.drained {
            isPaused=true
            enableSetNeedsDisplay=true
        }
        if frameData.isEmpty {return}
        let now=ProcessInfo.processInfo.systemUptime
        if first==0 {first=now;panel?.title=guestName+" · Metal"}
        if now-first>=2 {
            panel?.title=guestName+" · Metal · "+String(Int(Double(count)/(now-first)))+" guest FPS"+(captured ? " · ⌃⌥G to release":"")
            count=0;first=now
        }
    }
    func show(_ toggle:Bool){
        panel?.makeKeyAndOrderFront(nil)
        if toggle {panel?.toggleFullScreen(nil)}
    }
    func finish(){
        releaseMouse()
        stopping=true
        NotificationCenter.default.removeObserver(self,name:NSApplication.didChangeScreenParametersNotification,object:nil)
        dismissLoading()
        isPaused=true
        if socketFD>=0 {shutdown(socketFD,SHUT_RDWR)}
        panel?.delegate=nil
        panel?.close()
        panel=nil
        try? FileManager.default.removeItem(at:directory)
    }
    func windowWillClose(_ n:Notification){releaseMouse();if !stopping {onClose?()}}
    func windowDidResignKey(_ n:Notification){releaseMouse()}
    func send(_ id:Int32,_ type:Int32=0,_ code:Int32=0,_ value:Int32=0) {
        if socketFD<0{return}
        [id,type,code,value].withUnsafeBytes{ _=Darwin.send(socketFD,$0.baseAddress!,16,MSG_DONTWAIT) }
    }
    func releaseMouse(){
        if touching {send(0,3,57,-1);send(0,1,330,0);send(0);touching=false}
        if captured {
            for b:Int32 in [272,273,274] {send(3,1,b,0)}
            send(3)
            CGAssociateMouseAndMouseCursorPosition(1)
            NSCursor.unhide()
            captured=false
            panel?.title=guestName+" · Metal"
        }
        releasePower()
        for k in held {send(2,1,k,0)}
        send(2);held.removeAll()
    }
    func touch(_ e:NSEvent,begin:Bool){
        let p=convert(e.locationInWindow,from:nil)
        let scale=min(bounds.width/CGFloat(width),bounds.height/CGFloat(height))
        let x=(p.x-bounds.midX)/scale+CGFloat(width)/2
        let y=(bounds.midY-p.y)/scale+CGFloat(height)/2
        if begin {
            if x<0 || y<0 || x>=CGFloat(width) || y>=CGFloat(height){return}
            touching=true;track=(track+1)%65535
            send(0,3,47,0);send(0,3,57,track);send(0,1,330,1)
        }
        if !touching {return}
        let a=Int32(max(0,min(width-1,Int(x)))),b=Int32(max(0,min(height-1,Int(y))))
        send(0,3,53,a);send(0,3,54,b);send(0,3,0,a);send(0,3,1,b);send(0)
    }
    override func mouseDown(with e:NSEvent){
        if !pc {touch(e,begin:true);return}
        if !captured {
            captured=true
            panel?.acceptsMouseMovedEvents=true
            NSCursor.hide()
            CGAssociateMouseAndMouseCursorPosition(0)
            panel?.title=guestName+" · ⌃⌥G to release"
            return
        }
        send(3,1,272,1);send(3)
    }
    override func mouseUp(with e:NSEvent){
        if !pc {
            if touching {send(0,3,47,0);send(0,3,57,-1);send(0,1,330,0);send(0);touching=false}
        } else if captured {send(3,1,272,0);send(3)}
    }
    override func mouseMoved(with e:NSEvent){
        if captured {send(3,2,0,Int32(e.deltaX.rounded()));send(3,2,1,Int32(e.deltaY.rounded()));send(3)}
    }
    override func mouseDragged(with e:NSEvent){if pc {mouseMoved(with:e)}else{touch(e,begin:false)}}
    override func rightMouseDragged(with e:NSEvent){mouseMoved(with:e)}
    override func rightMouseDown(with e:NSEvent){if captured {send(3,1,273,1);send(3)}}
    override func rightMouseUp(with e:NSEvent){if captured {send(3,1,273,0);send(3)}}
    override func scrollWheel(with e:NSEvent){if captured {send(3,2,8,Int32(e.scrollingDeltaY.sign == .minus ? -1:1));send(3)}}
    static let keys:[UInt16:Int32]=[0:30,1:31,2:32,3:33,4:35,5:34,6:44,7:45,8:46,9:47,11:48,12:16,13:17,14:18,15:19,16:21,17:20,18:2,19:3,20:4,21:5,22:7,23:6,24:13,25:10,26:8,27:12,28:9,29:11,30:27,31:24,32:22,33:26,34:23,35:25,36:28,37:38,38:36,39:40,40:37,41:39,42:43,43:51,44:53,45:49,46:50,47:52,48:15,49:57,50:41,51:14,53:1,123:105,124:106,125:108,126:103]
    private func releasePower() {
        guard powerPressed else {return}
        send(1,1,116,0)
        send(1)
        powerPressed=false
    }
    override func keyDown(with e:NSEvent) {
        // F12 maps to the guest's dedicated power device, not its keyboard.
        if e.keyCode==111 {
            if !powerPressed && !e.isARepeat {
                powerPressed=true
                send(1,1,116,1)
                send(1)
            }
            return
        }
        if e.keyCode==5 && e.modifierFlags.contains([.control,.option]) {releaseMouse();return}
        if let k=Self.keys[e.keyCode] {held.insert(k);send(2,1,k,e.isARepeat ? 2:1);send(2)}
    }
    override func keyUp(with e:NSEvent){
        if e.keyCode==111 {releasePower();return}
        if let k=Self.keys[e.keyCode],held.remove(k) != nil {send(2,1,k,0);send(2)}
    }
    override func flagsChanged(with e:NSEvent){
        for (flag,k):(NSEvent.ModifierFlags,Int32) in [(.shift,42),(.option,56),(.control,29)] {
            let active=e.modifierFlags.contains(flag)
            if active != held.contains(k) {
                if active {held.insert(k)}else{held.remove(k)}
                send(2,1,k,active ? 1:0);send(2)
            }
        }
    }
}
